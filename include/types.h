#pragma once
#include <memory>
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
};
