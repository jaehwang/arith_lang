#include "array_ast.h"
#include "array_runtime.h"
#include "codegen.h"
#include "function_ast.h"
#include "llvm_compat.h"
#include "memory_runtime.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/Function.h"
#include <algorithm>
#include <stdexcept>
#include <vector>

// Forward declaration (defined in codegen.cpp)
CodeGen& getCodeGen();

namespace {
// base[i1][i2]... with the indexes already evaluated.
// AIDEV-NOTE: the order of evaluation in specs/arrays.md depends on this split: construct a Path first, evaluate the
// new value (if any), and only then call read() or makeUnique(), which look at the variable.
class Path {
public:
    explicit Path(ExprAST* expr) : base(expr) {
        while (auto* index = dynamic_cast<IndexExprAST*>(base)) {
            steps.push_back({index, nullptr});
            base = index->getArray();
        }
        std::reverse(steps.begin(), steps.end());

        variable = dynamic_cast<VariableExprAST*>(base);
        if (!variable) baseValue = base->codegen();
        for (auto& step : steps) step.index = step.expr->getIndex()->codegen();
    }

    // The value of the whole expression, which still belongs to its variable or array
    llvm::Value* read() const {
        auto& cg = getCodeGen();
        llvm::Value* value = variable ? cg.loadVariable(variable->getName(), variable->getNameLocation()) : baseValue;
        for (const auto& step : steps) {
            auto* slot = array_runtime::checkedSlot(value, step.index, step.expr->getIndexLocation());
            value = cg.getBuilder().CreateLoad(cg.toLLVMType(step.expr->getElementType()), slot, "element");
        }
        return value;
    }

    // Must follow read(), once the value has been retained or is no longer needed
    void releaseTemporary() const {
        if (!variable && returnsOwned(*base)) memory_runtime::release(getCodeGen().getBuilder(), baseValue);
    }

    // Slot of the last index, ready to be stored to. Every array on the way becomes unshared.
    llvm::Value* uniqueSlot() const {
        if (!variable) throw std::runtime_error("the target of an array change must be a variable");
        llvm::Value* slot = getCodeGen().getVariable(variable->getName());
        if (!slot) throw std::runtime_error("changed array '" + variable->getName() + "' has no storage");
        for (const auto& step : steps) {
            auto* array = array_runtime::makeUnique(slot, step.expr->getElementType().isManaged());
            slot = array_runtime::checkedSlot(array, step.index, step.expr->getIndexLocation());
        }
        return slot;
    }

private:
    struct Step {
        IndexExprAST* expr;
        llvm::Value* index;
    };
    ExprAST* base;
    VariableExprAST* variable = nullptr;
    llvm::Value* baseValue = nullptr;  // only if base is not a variable
    std::vector<Step> steps;
};
} // namespace

llvm::Value* ArrayLiteralAST::codegen() {
    auto& cg = getCodeGen();
    auto* type = cg.toLLVMType(element_type);
    std::vector<llvm::Value*> values;
    for (const auto& element : elements) values.push_back(cg.promoteTo(element->codegen(), type));

    auto* array = array_runtime::create(values.size(), element_type.isManaged());
    for (size_t i = 0; i < values.size(); ++i) {
        cg.getBuilder().CreateStore(values[i], array_runtime::uncheckedSlot(array, cg.getBuilder().getInt64(i)));
    }
    return array;
}

llvm::Value* IndexExprAST::codegen() {
    const Path path(this);
    auto* value = path.read();
    if (element_type.isManaged()) memory_runtime::retain(getCodeGen().getBuilder(), value);
    path.releaseTemporary();
    return value;
}

llvm::Value* IndexAssignExprAST::codegen() {
    auto& cg = getCodeGen();
    Path path(target.get());
    auto& builder = cg.getBuilder();
    auto* type = cg.toLLVMType(target->getElementType());
    auto* newValue = cg.promoteTo(value->codegen(), type);
    auto* slot = path.uniqueSlot();
    const bool isManaged = target->getElementType().isManaged();
    auto* old = isManaged ? builder.CreateLoad(type, slot, "old") : nullptr;
    builder.CreateStore(newValue, slot);
    if (old) memory_runtime::release(builder, old);
    return newValue;
}

// len, push and pop; called by FunctionCallAST::codegen
llvm::Value* codegenArrayBuiltin(const FunctionCallAST& call) {
    auto& cg = getCodeGen();
    auto* type = cg.toLLVMType(call.getElementType());
    const bool elementsManaged = call.getElementType().isManaged();
    Path path(call.getArgs().at(0).get());

    switch (call.getBuiltin()) {
        case Builtin::Len: {
            auto* length = array_runtime::length(path.read());
            path.releaseTemporary();
            return length;
        }
        case Builtin::Push: {
            auto* value = cg.promoteTo(call.getArgs().at(1)->codegen(), type);
            auto* array = array_runtime::makeUnique(path.uniqueSlot(), elementsManaged);
            cg.getBuilder().CreateStore(value, array_runtime::append(array));
            return array_runtime::length(array);
        }
        case Builtin::Pop: {
            // The element moves out of the array, so its reference goes to the caller
            auto* array = array_runtime::makeUnique(path.uniqueSlot(), elementsManaged);
            return cg.getBuilder().CreateLoad(type, array_runtime::removeLast(array, call.getCallLocation()), "last");
        }
        case Builtin::None: break;
    }
    throw std::runtime_error("not an array operation");
}

llvm::Value* ForStmtAST::codegen() {
    auto& cg = getCodeGen();
    auto& builder = cg.getBuilder();

    // AIDEV-NOTE: the loop holds a reference, so changes of the variable in the body go to a copy
    auto* array = iterable->codegen();
    cg.enterScope();  // owns the array, so that a return in the body releases it too
    if (returnsOwned(*iterable)) cg.own(array);
    auto* length = array_runtime::length(array);

    auto* function = builder.GetInsertBlock()->getParent();
    auto* startBB = builder.GetInsertBlock();
    auto* condBB = llvm::BasicBlock::Create(cg.getContext(), "forcond", function);
    auto* bodyBB = llvm::BasicBlock::Create(cg.getContext(), "forbody", function);
    auto* afterBB = llvm::BasicBlock::Create(cg.getContext(), "afterfor");
    builder.CreateBr(condBB);

    builder.SetInsertPoint(condBB);
    auto* index = builder.CreatePHI(builder.getInt64Ty(), 2, "index");
    index->addIncoming(builder.getInt64(0), startBB);
    builder.CreateCondBr(builder.CreateICmpULT(index, length), bodyBB, afterBB);

    builder.SetInsertPoint(bodyBB);
    auto* type = cg.toLLVMType(element_type);
    auto* element = builder.CreateLoad(type, array_runtime::uncheckedSlot(array, index), var_name);
    if (element_type.isManaged()) memory_runtime::retain(builder, element);
    cg.enterScope();
    auto* variable = cg.declareVariable(var_name, /*is_mutable=*/false, var_location, type, element_type);
    builder.CreateStore(element, variable);
    if (element_type.isManaged()) cg.ownVariable(variable);
    if (!body->codegen()) return nullptr;
    cg.exitScope();

    // Next element, unless the body already returned
    if (!isTerminated(*builder.GetInsertBlock())) {
        index->addIncoming(builder.CreateAdd(index, builder.getInt64(1)), builder.GetInsertBlock());
        builder.CreateBr(condBB);
    }

    function->insert(function->end(), afterBB);
    builder.SetInsertPoint(afterBB);
    cg.exitScope();
    return llvm::ConstantFP::get(cg.getContext(), llvm::APFloat(0.0));
}
