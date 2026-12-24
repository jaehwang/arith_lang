#pragma once
#include <memory>
#include <string>
#include <utility>
#include <vector>

// Ordered so that each numeric kind widens to the ones after it: Bool -> Int -> Float
enum class TypeKind { Bool, Int, Float, String, Function, Array };

// Static type of an ArithLang value (see specs/types.md)
struct Type {
    TypeKind kind = TypeKind::Float;
    std::vector<Type> params;            // only for Function
    std::shared_ptr<const Type> result;  // only for Function, never null there
    std::shared_ptr<const Type> element; // only for Array, never null there

    Type() = default;
    Type(TypeKind kind) : kind(kind) {}

    static Type function(std::vector<Type> params, Type result) {
        Type t(TypeKind::Function);
        t.params = std::move(params);
        t.result = std::make_shared<const Type>(std::move(result));
        return t;
    }

    static Type array(Type element) {
        Type t(TypeKind::Array);
        t.element = std::make_shared<const Type>(std::move(element));
        return t;
    }

    bool isArray() const { return kind == TypeKind::Array; }
    bool isFunction() const { return kind == TypeKind::Function; }
    // True if values are reference-counted objects (specs/memory.md)
    // AIDEV-TODO: becomes isArray() || isFunction(); each part turns on its own kind until they are merged
    bool isManaged() const { return isFunction(); }
    bool isNumeric() const { return kind <= TypeKind::Float; }

    // Function types match only when every parameter and the result match, array types when the elements do
    bool operator==(const Type& other) const {
        if (kind != other.kind) return false;
        if (isArray()) return *element == *other.element;
        return !isFunction() || (params == other.params && *result == *other.result);
    }

    // Written the same way as an annotation, e.g. "fn(int, float) -> bool"
    std::string toString() const {
        switch (kind) {
            case TypeKind::Bool: return "bool";
            case TypeKind::Int: return "int";
            case TypeKind::Float: return "float";
            case TypeKind::String: return "string";
            case TypeKind::Array: return "[" + element->toString() + "]";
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
