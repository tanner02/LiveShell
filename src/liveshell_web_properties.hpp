// Bounded host-supplied Web wallpaper property values. GPL-3.0.
#pragma once
#include "liveshell_text_utf8.hpp"
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace liveshell_web_properties {
using Value = std::variant<bool,double,std::string>;
using Batch = std::vector<std::pair<std::string,Value>>;
inline constexpr std::size_t maxSettings=64,maxNameBytes=128,maxStringBytes=1024,maxBatchBytes=16384;

inline bool valid_utf8(const std::string& text) {
    std::size_t offset = 0;
    while (offset < text.size()) {
        unsigned scalar;
        if (!liveshell_text_utf8::next_scalar(text.data(),text.size(),offset,scalar)) return false;
    }
    return true;
}

inline bool valid(const Batch& batch) {
    if (batch.size()>maxSettings) return false;
    std::size_t bytes=0;
    for (std::size_t i=0;i<batch.size();++i) {
        const auto& [name,value]=batch[i];
        if (name.empty()||name.size()>maxNameBytes||name.find('\0')!=std::string::npos||!valid_utf8(name)) return false;
        for (std::size_t prior=0;prior<i;++prior) if (batch[prior].first==name) return false;
        bytes+=name.size();
        if (const auto* string=std::get_if<std::string>(&value)) {
            if (string->size()>maxStringBytes||!valid_utf8(*string)) return false;
            bytes+=string->size();
        } else if (const auto* number=std::get_if<double>(&value)) {
            if (!std::isfinite(*number)) return false;
            bytes+=8;
        } else if (std::holds_alternative<bool>(value)) ++bytes;
        else return false;
        if (bytes>maxBatchBytes) return false;
    }
    return true;
}
} // namespace liveshell_web_properties
