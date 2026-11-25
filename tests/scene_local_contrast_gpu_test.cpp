#include "../tools/gpu/scene_effect_chain.hpp"
#include "../src/liveshell_prepared_scene.hpp"

#include <cassert>
#include <cstdio>

int main() {
    using liveshell_layers::Effect;
    using liveshell_canvas::Canvas;
    liveshell_frame::GpuRenderer context;
    assert(context.begin_frame({1,320,180,0}));
    liveshell_gpu_scene::EffectChain chain;
    Effect pulse;
    pulse.type = "pulse";
    pulse.tintlow = pulse.tinthigh = {.64,.84,.44};
    Effect filter;
    filter.type = "localcontrast";
    filter.amount = 3.0699999;
    filter.blurScale = {.57,2};

    liveshell_layers::PreparedScene frame;
    frame.outputWidth = 320;
    frame.outputHeight = 180;
    frame.authoredWidth = 320;
    frame.authoredHeight = 180;
    frame.layers.resize(1);
    frame.layers[0].width = 320;
    frame.layers[0].height = 180;
    frame.layers[0].effects = {pulse,filter};
    frame.geometry.resize(1);
    std::vector<std::uint8_t> packet;
    std::string error;
    assert(liveshell_prepared::encode_scene(frame,1,packet,error));
    assert(packet.size() == 1000 && packet[584] == 7);
    liveshell_layers::PreparedScene decoded;
    assert(liveshell_prepared::decode_scene(packet.data(),packet.size(),1,decoded,error));
    assert(decoded.layers[0].effects[1].blurScale == filter.blurScale);
    assert(decoded.layers[0].effects[1].amount == filter.amount);
    auto truncated = packet;
    truncated.pop_back();
    assert(!liveshell_prepared::decode_scene(truncated.data(),truncated.size(),1,decoded,error));
    assert(decoded.layers[0].effects[1].amount == filter.amount);
    frame.layers[0].effects[1].mask = 0;
    assert(!liveshell_prepared::encode_scene(frame,1,packet,error));
    assert(packet.size() == 1000);

    GLuint fbo = 0;
    glGenFramebuffers(1,&fbo);
    for (const auto size : {std::array<int,2>{43,31},std::array<int,2>{77,129},std::array<int,2>{3,5}}) {
        const int width = size[0], height = size[1];
        Canvas image(width,height);
        auto entry = image.pixels;
        auto actual = image.pixels;
        auto expected = image.pixels;
        auto wrongSource = image.pixels;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const auto i = (std::size_t(y) * width + x) * 4;
                image.pixels[i] = (x * 37 + y * 5 + 12) % 256;
                image.pixels[i + 1] = (x * 2 + y * 35 + 45) % 256;
                image.pixels[i + 2] = (x * 47 + y * 19 + 33) % 256;
                image.pixels[i + 3] = (x + y) % 4 ? (x * 3 + y * 37 + 71) % 256 : 0;
            }
        }
        const auto byteCount = entry.size();
        const auto scratchBytes = 4 * std::size_t(liveshell_local_contrast::quarter(width)) *
            liveshell_local_contrast::quarter(height);
        std::vector<std::uint8_t> first(scratchBytes), second(scratchBytes);
        const char* reason = nullptr;
        for (std::size_t i = 0; i < byteCount; ++i) {
            const auto channel = i % 4;
            entry[i] = channel == 3 ? image.pixels[i] :
                liveshell_canvas::byte(image.pixels[i] * pulse.tintlow[channel]);
        }
        const liveshell_local_contrast::Parameters params{filter.amount,filter.blurScale};
        assert(liveshell_local_contrast::apply(entry.data(),byteCount,expected.data(),byteCount,
            first.data(),second.data(),scratchBytes,width,height,params,reason));
        assert(liveshell_local_contrast::apply(image.pixels.data(),byteCount,wrongSource.data(),byteCount,
            first.data(),second.data(),scratchBytes,width,height,params,reason));

        GLuint texture = 0;
        glGenTextures(1,&texture);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,texture);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,image.pixels.data());
        const std::vector<const Canvas*> assets{&image};
        const std::vector<GLuint> textures{texture};
        chain.initialize_assets(assets);
        chain.begin_frame();
        GLuint result = 0;
        assert(chain.render(decoded.layers[0],0,textures,assets,result,error));
        assert(chain.gpu_passes() == 5 && chain.cpu_layers() == 0);
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,result,0);
        assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,actual.data());
        assert(glGetError() == GL_NO_ERROR);
        int maxError = 0;
        std::size_t testedSource = 0;
        for (std::size_t i = 0; i < byteCount; ++i) {
            const int delta = std::abs(int(actual[i]) - int(expected[i]));
            maxError = std::max(maxError,delta);
            testedSource += std::abs(int(actual[i]) - int(wrongSource[i])) > 4;
            if (i % 4 == 3) assert(actual[i] == image.pixels[i]);
        }
        std::fprintf(stderr,"local contrast %dx%d channels=%zu max_error=%d wrong_entry_witnesses=%zu\n",
            width,height,byteCount,maxError,testedSource);
        assert(maxError <= 4 && testedSource > byteCount / 8);
        glDeleteTextures(1,&texture);
    }
    assert(chain.cleanup(error));
    glDeleteFramebuffers(1,&fbo);
    assert(context.cleanup());
}
