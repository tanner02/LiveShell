// Bounded scene artwork shared by the authority and selected renderer. GPL-3.0.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace liveshell_scene_artwork {
inline constexpr int max_axis=256;
enum class Provider { None, Current, Previous };
struct Image {
 int width=0,height=0;
 std::vector<std::uint8_t> pixels;
};
using Pair=std::array<std::optional<Image>,2>;
using Indices=std::array<int,2>;
inline constexpr Indices no_indices{-1,-1};

inline bool valid(const Image& image) {
 return image.width>0&&image.width<=max_axis&&image.height>0&&image.height<=max_axis&&
     image.pixels.size()==std::size_t(image.width)*image.height*4;
}
inline std::size_t count(const Pair& pair) {return std::size_t(bool(pair[0]))+std::size_t(bool(pair[1]));}
inline bool isProvider(Provider provider) {return provider==Provider::Current||provider==Provider::Previous;}
inline Provider parse(std::string_view name) {
 if(name=="current")return Provider::Current;
 if(name=="previous")return Provider::Previous;
 return Provider::None;
}
inline int assetIndex(const Indices& indices,Provider provider) {
 return isProvider(provider)?indices[provider==Provider::Current?0:1]:-1;
}
inline int assetIndex(const Pair& pair,Provider provider,std::size_t staticCount) {
 const Indices indices{pair[0]?int(staticCount):-1,pair[1]?int(staticCount+bool(pair[0])):-1};
 return assetIndex(indices,provider);
}
} // namespace liveshell_scene_artwork
