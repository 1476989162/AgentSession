// json.h - 轻量 JSON 解析器（无第三方依赖）
// 仅支持本项目所需：对象、数组、字符串、数字、布尔、null。
// 解析采用原地索引式树，不做完整 DOM 拷贝以控制内存。
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sb {

namespace detail {
struct JsonParser;
}


class JsonValue {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    JsonValue() = default;

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBool() const { return type_ == Type::Bool; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool asBool(bool def = false) const { return type_ == Type::Bool ? bool_ : def; }
    double asNumber(double def = 0.0) const { return type_ == Type::Number ? num_ : def; }
    const std::string& asString() const { return str_; }

    // 对象取值，找不到返回 nullptr
    const JsonValue* find(std::string_view key) const;
    // 便捷取字符串
    std::string getString(std::string_view key, const std::string& def = std::string()) const;
    bool getBool(std::string_view key, bool def = false) const;
    double getNumber(std::string_view key, double def = 0.0) const;
    // 嵌套路径 a.b.c
    const JsonValue* findPath(std::string_view path) const;

    const std::vector<JsonValue>& items() const { return arr_; }
    const std::vector<std::pair<std::string, JsonValue>>& members() const { return obj_; }

    // 解析整段文本；失败返回 false，errorOut 给出行号附近信息
    static bool parse(std::string_view text, JsonValue& out, std::string* errorOut = nullptr);

private:
    friend struct sb::detail::JsonParser;
    Type type_ = Type::Null;
    bool bool_ = false;
    double num_ = 0.0;
    std::string str_;
    std::vector<JsonValue> arr_;
    std::vector<std::pair<std::string, JsonValue>> obj_;
};

// JSON 字符串转义（输出带引号的内容）
std::string jsonEscape(std::string_view raw);
// 追加 "key":"value" 形式的片段
void jsonAppendString(std::string& out, std::string_view raw);

}  // namespace sb
