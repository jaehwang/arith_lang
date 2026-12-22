#pragma once
#include <memory>
#include <string>
#include <utility>
#include <vector>

// Ordered so that each numeric kind widens to the ones after it: Bool -> Int -> Float
enum class TypeKind { Bool, Int, Float, String, Function };

// Static type of an ArithLang value (see specs/types.md)
struct Type {
    TypeKind kind = TypeKind::Float;
    std::vector<Type> params;            // only for Function
    std::shared_ptr<const Type> result;  // only for Function, never null there

    Type() = default;
    Type(TypeKind kind) : kind(kind) {}

    static Type function(std::vector<Type> params, Type result) {
        Type t(TypeKind::Function);
        t.params = std::move(params);
        t.result = std::make_shared<const Type>(std::move(result));
        return t;
    }

    bool isFunction() const { return kind == TypeKind::Function; }
    bool isNumeric() const { return kind <= TypeKind::Float; }

    // Function types match only when every parameter and the result match
    bool operator==(const Type& other) const {
        if (kind != other.kind) return false;
        return !isFunction() || (params == other.params && *result == *other.result);
    }

    // Written the same way as an annotation, e.g. "fn(int, float) -> bool"
    std::string toString() const {
        switch (kind) {
            case TypeKind::Bool: return "bool";
            case TypeKind::Int: return "int";
            case TypeKind::Float: return "float";
            case TypeKind::String: return "string";
            case TypeKind::Function: break;
        }
        std::string text = "fn(";
        for (size_t i = 0; i < params.size(); ++i) {
            if (i > 0) text += ", ";
            text += params[i].toString();
        }
        return text + ") -> " + result->toString();
    }
};
