// Canvas 2D point filters in sRGB. GPL-3.0.
#pragma once
#include "liveshell_canvas_blur.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace liveshell_canvas_color_filter {

enum class Kind {
    Brightness = 0,
    Contrast = 1,
    Grayscale = 2,
    HueRotate = 3,
    Invert = 4,
    Opacity = 5,
    Saturate = 6,
    Sepia = 7,
    Blur = 8,
    DropShadow = 9,
};

class Filter {
public:
    static constexpr std::size_t max_stages = 8;
    static constexpr double max_shadow_offset = 512.;

    bool append(Kind kind, double amount) {
        if (!std::isfinite(amount) || (kind != Kind::HueRotate && amount < 0.0)) {
            return false;
        }

        Stage stage;
        switch (kind) {
        case Kind::Blur:
            if (amount == 0.0) return true;
            if (amount > 128.0) return false;
            stage.sigma = amount;
            break;
        case Kind::Brightness:
        case Kind::Contrast:
        case Kind::Saturate:
            // Leave room for every product and sum in a matrix row.
            if (amount > std::numeric_limits<double>::max() / 8.0) return false;
            if (amount == 1.0) return true;
            if (kind == Kind::Saturate) {
                set_saturate(stage, amount);
            } else {
                stage.rgb = diagonal(amount);
                if (kind == Kind::Contrast) stage.offset = 0.5 * (1.0 - amount);
            }
            break;
        case Kind::HueRotate: {
            constexpr double full_turn = 6.28318530717958647693;
            if (std::fmod(amount, full_turn) == 0.0) return true;
            set_hue_rotate(stage, amount);
            break;
        }
        case Kind::Grayscale:
        case Kind::Invert:
        case Kind::Sepia:
            amount = std::min(amount, 1.0);
            if (amount == 0.0) return true;
            if (kind == Kind::Invert) {
                stage.rgb = diagonal(1.0 - 2.0 * amount);
                stage.offset = amount;
            } else if (kind == Kind::Grayscale) {
                stage.rgb = blend_identity({0.2126, 0.7152, 0.0722,
                                            0.2126, 0.7152, 0.0722,
                                            0.2126, 0.7152, 0.0722}, amount);
            } else {
                stage.rgb = blend_identity({0.393, 0.769, 0.189,
                                            0.349, 0.686, 0.168,
                                            0.272, 0.534, 0.131}, amount);
            }
            break;
        case Kind::Opacity:
            stage.alpha = std::min(amount, 1.0);
            if (stage.alpha == 1.0) return true;
            break;
        default:
            return false;
        }

        if (size_ == stages_.size()) return false;
        stages_[size_++] = stage;
        hasPointStages_ |= stage.sigma==0;
        return true;
    }

    bool appendDropShadow(double sigma,double dx,double dy,std::array<double,4> rgba) {
        if (!(sigma>=0&&sigma<=128.) || !(std::abs(dx)<=max_shadow_offset&&std::abs(dy)<=max_shadow_offset) ||
            !std::all_of(rgba.begin(),rgba.end(),[](double value){return value>=0&&value<=1;}))return false;
        if (rgba[3]==0) return true;
        if (size_==stages_.size())return false;
        Stage stage;
        stage.sigma=sigma;
        stage.shadowColor=rgba;
        stage.shadowOffset={dx,dy};
        stages_[size_++]=stage;
        return true;
    }

    bool active() const { return size_ != 0; }
    bool pointActive() const { return hasPointStages_; }
    double singleBlur() const {
        return size_ == 1 && !stages_[0].shadow() ? stages_[0].sigma : 0.;
    }
    int spatialRadius() const {
        int radius = 0;
        for (std::size_t i=0;i<size_;++i) {
            const auto& stage=stages_[i];
            const int blur=liveshell_canvas_blur::radius(stage.sigma);
            const auto [dx,dy]=stage.shadowOffset;
            radius+=stage.shadow() ? std::max(1,blur+int(std::ceil(std::max(std::abs(dx),std::abs(dy))))) : blur;
        }
        return radius;
    }
    std::size_t spatialScratchBuffers() const {
        for (std::size_t i=0;i<size_;++i)
            if (stages_[i].shadow()&&stages_[i].sigma>0)return 3;
        return 2;
    }
    std::size_t spatialPassWork() const {
        std::size_t passes=0;
        for(std::size_t i=0;i<size_;++i) {
            const auto& stage=stages_[i];
            const auto sigma=stage.sigma;
            const int kernel=sigma==0?0:sigma<2?2*(2*liveshell_canvas_blur::radius(sigma)+1):6;
            passes+=stage.shadow()?kernel+5:std::max(1,kernel);
        }
        return passes;
    }

    bool packGpu(std::array<float, 4 * 4 * max_stages>& rows, std::size_t& outStages,
                 bool tolerantInput) const {
        constexpr double float_epsilon = std::numeric_limits<float>::epsilon();
        constexpr double float_max = std::numeric_limits<float>::max();
        constexpr double max_rounding_error = 0.01 / 255.0;
        constexpr double max_input_gain = 1.05;
        outStages = 0;
        rows.fill(0.0f);
        double rgb_error = float_epsilon;
        double alpha_error = float_epsilon;
        double input_gain = 1.0;
        for (std::size_t index = 0; index < size_; ++index) {
            const Stage& stage = stages_[index];
            if (stage.spatial()) return false;
            if (!std::isfinite(stage.offset) || std::abs(stage.offset) > float_max) return false;
            if (!std::isfinite(stage.alpha) || std::abs(stage.alpha) > float_max) return false;
            const auto offset = static_cast<float>(stage.offset);
            const auto alpha = static_cast<float>(stage.alpha);
            double stage_gain = 0.0;
            double stage_error = 0.0;
            for (std::size_t channel = 0; channel < 3; ++channel) {
                const std::size_t row = channel * 3;
                const std::size_t packed = index * 16 + channel * 4;
                double gain = 0.0;
                double cast_error = std::abs(stage.offset - offset);
                for (std::size_t input = 0; input < 3; ++input) {
                    const double coefficient = stage.rgb[row + input];
                    if (!std::isfinite(coefficient) || std::abs(coefficient) > float_max) return false;
                    const auto gpu_coefficient = static_cast<float>(coefficient);
                    rows[packed + input] = gpu_coefficient;
                    gain += std::abs(coefficient);
                    cast_error += std::abs(coefficient - gpu_coefficient);
                }
                rows[packed + 3] = offset;
                // Inputs are clamped to [0, 1]. Bound the dot product and offset
                // rounding even when the shader uses separate multiplies and adds.
                const double arithmetic_error = 8.0 * float_epsilon *
                    (gain + std::abs(stage.offset) + cast_error + 1.0);
                stage_gain = std::max(stage_gain, gain);
                stage_error = std::max(stage_error, gain * rgb_error + cast_error + arithmetic_error);
            }
            rows[index * 16 + 12] = alpha;
            rgb_error = stage_error;
            alpha_error = stage.alpha * alpha_error + std::abs(stage.alpha - alpha) + float_epsilon;
            if (rgb_error > max_rounding_error || alpha_error > max_rounding_error) return false;
            input_gain *= stage_gain;
        }
        // Interpolated source samples may already differ from the CPU by a byte.
        if (tolerantInput && input_gain > max_input_gain) return false;
        outStages = size_;
        return true;
    }

    std::array<uint8_t, 4> apply(std::array<uint8_t, 4> rgba) const {
        if (!active()) return rgba;
        std::array<double, 4> channels = {
            rgba[0] / 255.0, rgba[1] / 255.0, rgba[2] / 255.0, rgba[3] / 255.0,
        };
        for (std::size_t index = 0; index < size_; ++index) {
            const Stage& stage = stages_[index];
            if (!stage.spatial()) apply_stage(channels,stage);
        }
        for (std::size_t index = 0; index < rgba.size(); ++index) {
            rgba[index] = static_cast<uint8_t>(std::lround(channels[index] * 255.0));
        }
        return rgba;
    }
    void applySpatial(std::vector<liveshell_canvas_blur::Pixel>& pixels,
                      std::vector<liveshell_canvas_blur::Pixel>& scratch,int width,int height) const {
        for (std::size_t i=0;i<size_;++i) {
            const auto& stage=stages_[i];
            if (stage.shadow()) {
                const auto [dx,dy]=stage.shadowOffset;
                liveshell_canvas_blur::dropShadow(pixels,scratch,width,height,stage.sigma,dx,dy,stage.shadowColor);
            } else if (stage.sigma!=0) {
                liveshell_canvas_blur::apply(pixels,scratch,width,height,stage.sigma);
            } else {
                for (auto& p:pixels) {
                    if (!(p[3]>0)) continue;
                    const double alpha=p[3];
                    std::array<double,4> channels{p[0]/alpha,p[1]/alpha,p[2]/alpha,alpha};
                    apply_stage(channels,stage);
                    p={float(channels[0]*channels[3]),float(channels[1]*channels[3]),
                       float(channels[2]*channels[3]),float(channels[3])};
                }
            }
        }
    }

private:
    using Matrix = std::array<double, 9>;

    static constexpr Matrix diagonal(double value) {
        return {value, 0.0, 0.0, 0.0, value, 0.0, 0.0, 0.0, value};
    }

    struct Stage {
        Matrix rgb = diagonal(1.0);
        double offset = 0.0;
        double alpha = 1.0;
        double sigma = 0.0;
        std::array<double,2> shadowOffset{};
        std::array<double,4> shadowColor{};
        bool shadow() const { return shadowColor[3]>0; }
        bool spatial() const { return sigma>0||shadow(); }
    };

    static void apply_stage(std::array<double,4>& channels,const Stage& stage) {
        const auto input=channels;
        for(std::size_t channel=0;channel<3;++channel) {
            const auto row=channel*3;
            channels[channel]=std::clamp(stage.rgb[row]*input[0]+stage.rgb[row+1]*input[1]+
                stage.rgb[row+2]*input[2]+stage.offset,0.0,1.0);
        }
        channels[3]*=stage.alpha;
    }

    static Matrix blend_identity(Matrix matrix, double amount) {
        for (auto& coefficient : matrix) coefficient *= amount;
        matrix[0] += 1.0 - amount;
        matrix[4] += 1.0 - amount;
        matrix[8] += 1.0 - amount;
        return matrix;
    }

    static void set_saturate(Stage& stage, double amount) {
        constexpr double r = 0.213;
        constexpr double g = 0.715;
        constexpr double b = 0.072;
        stage.rgb = {
            r + (1.0 - r) * amount, g - g * amount, b - b * amount,
            r - r * amount, g + (1.0 - g) * amount, b - b * amount,
            r - r * amount, g - g * amount, b + (1.0 - b) * amount,
        };
    }

    static void set_hue_rotate(Stage& stage, double angle) {
        const double c = std::cos(angle);
        const double s = std::sin(angle);
        stage.rgb = {
            0.213 + 0.787 * c - 0.213 * s, 0.715 - 0.715 * c - 0.715 * s, 0.072 - 0.072 * c + 0.928 * s,
            0.213 - 0.213 * c + 0.143 * s, 0.715 + 0.285 * c + 0.140 * s, 0.072 - 0.072 * c - 0.283 * s,
            0.213 - 0.213 * c - 0.787 * s, 0.715 - 0.715 * c + 0.715 * s, 0.072 + 0.928 * c + 0.072 * s,
        };
    }

    std::array<Stage, max_stages> stages_{};
    std::size_t size_ = 0;
    bool hasPointStages_ = false;
};

} // namespace liveshell_canvas_color_filter
