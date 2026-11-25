#include "../tools/gpu/scene_local_contrast_pass.hpp"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <vector>

int main() {
    namespace blur = liveshell_quarter_blur;
    using liveshell_canvas::Canvas;

    liveshell_frame::GpuRenderer context;
    assert(context.begin_frame({1,320,180,0}));
    liveshell_gpu_scene::LocalContrastPass pass;
    std::string error;
    GLuint textures[3]{}, readback = 0;
    glGenTextures(3,textures);
    glGenFramebuffers(1,&readback);

    Canvas mask(9,5);
    for (int y = 0; y < mask.height; ++y) {
        for (int x = 0; x < mask.width; ++x) {
            const auto at = (y * mask.width + x) * 4;
            mask.pixels[at] = (x * 61 + y * 23) % 256;
            mask.pixels[at + 1] = 255 - mask.pixels[at];
        }
    }
    glBindTexture(GL_TEXTURE_2D,textures[2]);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,mask.width,mask.height,0,GL_RGBA,GL_UNSIGNED_BYTE,mask.pixels.data());

    int maxError = 0;
    std::size_t compared = 0;
    for (const auto size : {std::array<int,2>{31,27},std::array<int,2>{3,5}}) {
        const int width = size[0], height = size[1];
        Canvas source(width,height);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const auto at = (y * width + x) * 4;
                source.pixels[at] = (x * 37 + y * 13 + 17) % 251;
                source.pixels[at + 1] = (x * 13 + y * 29 + 39) % 251;
                source.pixels[at + 2] = (x * 17 + y * 53 + 14) % 251;
                source.pixels[at + 3] = (x + y) % 7 ? 50 + (x * 31 + y * 23) % 201 : 0;
            }
        }
        glBindTexture(GL_TEXTURE_2D,textures[0]);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,source.pixels.data());
        glBindTexture(GL_TEXTURE_2D,textures[1]);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);

        const auto bytes = source.pixels.size();
        const auto scratchBytes = 4 * std::size_t(blur::quarter(width)) * blur::quarter(height);
        std::vector<std::uint8_t> first(scratchBytes), second(scratchBytes), actual(bytes), expected(bytes);
        for (int xKernel : {3,7,13}) {
            for (int yKernel : {3,7,13}) {
                for (int composite = 0; composite < 4; ++composite) {
                    for (bool masked : {false,true}) {
                        for (bool blurAlpha : {false,true}) {
                            const blur::Params params{{xKernel,yKernel},{.71,1.69},{.41,.52,.63},
                                                      {1.29,-.67},1.51,composite,blurAlpha};
                            const auto maskScale = masked ? std::array<double,2>{7. / 9,3. / 5} :
                                                            std::array<double,2>{1,1};
                            const char* reason = nullptr;
                            assert(blur::apply(source.pixels.data(),bytes,expected.data(),first.data(),second.data(),
                                scratchBytes,width,height,params,masked ? &mask : nullptr,maskScale,reason));
                            if (!pass.render_to(textures[0],textures[1],width,height,params,
                                                masked ? textures[2] : 0,maskScale,error)) {
                                std::fprintf(stderr,"%s\n",error.c_str());
                                return 1;
                            }
                            glBindFramebuffer(GL_FRAMEBUFFER,readback);
                            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,textures[1],0);
                            glReadBuffer(GL_COLOR_ATTACHMENT0);
                            assert(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);
                            glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,actual.data());
                            assert(glGetError() == GL_NO_ERROR);
                            for (std::size_t channel = 0; channel < bytes; ++channel) {
                                const int delta = std::abs(int(actual[channel]) - int(expected[channel]));
                                maxError = std::max(maxError,delta);
                                if (!blurAlpha && channel % 4 == 3) assert(actual[channel] == source.pixels[channel]);
                            }
                            compared += bytes;
                        }
                    }
                }
            }
        }
        assert(!pass.render_to(textures[0],textures[1],width,height,{},textures[1],{1,1},error));
        assert(!pass.render_to(textures[0],textures[1],width,height,{},0,{.5,1},error));
    }
    std::printf("Quarter-size Blur compared %zu RGBA channels, maximum error %d\n",compared,maxError);
    assert(maxError <= 1);
    assert(pass.cleanup(error));
    glDeleteFramebuffers(1,&readback);
    glDeleteTextures(3,textures);
    assert(context.cleanup());
}
