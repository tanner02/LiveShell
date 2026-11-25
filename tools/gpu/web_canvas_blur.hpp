// Region-local separable blur of a Canvas path's alpha coverage. GPL-3.0.
#pragma once

namespace liveshell_web {

class CanvasBlur {
public:
    static constexpr int maxRadius = 45;
    static constexpr std::size_t maxPixels = 1u << 20;
    static constexpr int taps(int radius) { return 1+2*((radius+1)/2); }

    bool initialize() {
        if (program_) return true;
        constexpr const char* vertex = R"GLSL(#version 330 core
void main() {
    const vec2 points[3] = vec2[3](vec2(-1,-1),vec2(3,-1),vec2(-1,3));
    gl_Position=vec4(points[gl_VertexID],0,1);
}
)GLSL";
        constexpr const char* fragment = R"GLSL(#version 330 core
uniform sampler2D maskImage, backdrop;
uniform ivec2 maskOffset, targetOffset;
uniform int pairCount;
uniform float centerWeight;
uniform vec2 pairs[23];
uniform vec4 paint;
uniform bool vertical;
out vec4 pixel;
void main() {
    ivec2 p=ivec2(gl_FragCoord.xy)+maskOffset;
    vec2 pixelSize=1./vec2(textureSize(maskImage,0));
    vec2 base=(vec2(p)+.5)*pixelSize;
    vec2 axis=vertical?vec2(0,pixelSize.y):vec2(pixelSize.x,0);
    float sum=texelFetch(maskImage,p,0).r*centerWeight;
    for(int i=0;i<pairCount;++i){
        vec2 delta=axis*pairs[i].x;
        sum+=(texture(maskImage,base+delta).r+texture(maskImage,base-delta).r)*pairs[i].y;
    }
    if(!vertical){pixel=vec4(sum,0,0,1);return;}
    vec4 dest=texelFetch(backdrop,ivec2(gl_FragCoord.xy)+targetOffset,0);
    float alpha=floor(clamp(sum*paint.a,0.,1.)*255.+.5)/255.;
    if(alpha==0.){pixel=dest;return;}
    float under=dest.a*(1.-alpha);
    float total=alpha+under;
    pixel=vec4((paint.rgb*alpha+dest.rgb*under)/total,total);
}
)GLSL";
        const GLuint vs=compile(GL_VERTEX_SHADER,vertex),fs=compile(GL_FRAGMENT_SHADER,fragment);
        GLint linked=0;
        if(vs&&fs){
            program_=glCreateProgram();
            glAttachShader(program_,vs);
            glAttachShader(program_,fs);
            glLinkProgram(program_);
            glGetProgramiv(program_,GL_LINK_STATUS,&linked);
        }
        if(vs)glDeleteShader(vs);
        if(fs)glDeleteShader(fs);
        if(!linked){release();return false;}
        glGenTextures(GLsizei(textures_.size()),textures_.data());
        return std::all_of(textures_.begin(),textures_.end(),[](GLuint name){return name!=0;});
    }

    bool render(GLuint vao,GLuint draw,GLuint read,GLuint destination,const std::array<int,4>& bounds,
                const std::array<int,4>& output,const std::vector<std::uint8_t>& coverage,
                liveshell_canvas::Color color,double alpha,double sigma) {
        const auto [left,top,right,bottom]=bounds;
        const auto [x,y,w,h]=output;
        const int width=right-left,height=bottom-top;
        prepareTexture(0,width,height,GL_R8,GL_RED,GL_UNSIGNED_BYTE,coverage.data());
        if(sigma>0.)prepareTexture(1,width,height,GL_R32F,GL_RED,GL_FLOAT,nullptr);
        prepareTexture(2,w,h,GL_RGBA8,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        for(GLenum state:{GL_SCISSOR_TEST,GL_BLEND,GL_DEPTH_TEST,GL_STENCIL_TEST,GL_CULL_FACE,
                GL_DITHER,GL_FRAMEBUFFER_SRGB,GL_COLOR_LOGIC_OP,GL_RASTERIZER_DISCARD})glDisable(state);
        glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
        glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        glBindVertexArray(vao);
        glUseProgram(program_);
        const int radius=liveshell_canvas_blur::radius(sigma);
        const auto weights=kernel(sigma,radius);
        std::array<float,2*((maxRadius+1)/2)> pairs{};
        int pairCount=0;
        for(int i=1;i<=radius;i+=2){
            const float next=i<radius?weights[i+1]:0.f;
            const float sum=weights[i]+next;
            if(sum==0.f)continue;
            pairs[2*pairCount]=float(i)+next/sum;
            pairs[2*pairCount+1]=sum;
            ++pairCount;
        }
        glUniform2fv(glGetUniformLocation(program_,"pairs[0]"),pairCount,pairs.data());
        glUniform1i(glGetUniformLocation(program_,"pairCount"),pairCount);
        glUniform1f(glGetUniformLocation(program_,"centerWeight"),weights[0]);
        glUniform1i(glGetUniformLocation(program_,"maskImage"),0);
        glUniform1i(glGetUniformLocation(program_,"backdrop"),1);
        glActiveTexture(GL_TEXTURE1);
        glBindSampler(1,0);
        glBindTexture(GL_TEXTURE_2D,destination);
        glActiveTexture(GL_TEXTURE0);
        glBindSampler(0,0);
        const GLint mode=glGetUniformLocation(program_,"vertical");
        const GLint offset=glGetUniformLocation(program_,"maskOffset");
        glBindTexture(GL_TEXTURE_2D,textures_[0]);
        if(sigma>0.){
            if(!attach(GL_DRAW_FRAMEBUFFER,draw,textures_[1]))return false;
            glDrawBuffer(GL_COLOR_ATTACHMENT0);
            glViewport(0,0,width,height);
            glUniform1i(mode,0);
            glUniform2i(offset,0,0);
            glDrawArrays(GL_TRIANGLES,0,3);
            glBindTexture(GL_TEXTURE_2D,textures_[1]);
        }
        if(!attach(GL_DRAW_FRAMEBUFFER,draw,textures_[2]))return false;
        glDrawBuffer(GL_COLOR_ATTACHMENT0);
        glViewport(0,0,w,h);
        glUniform1i(mode,1);
        glUniform2i(offset,x-left,y-top);
        glUniform2i(glGetUniformLocation(program_,"targetOffset"),x,y);
        glUniform4f(glGetUniformLocation(program_,"paint"),color.r/255.f,color.g/255.f,color.b/255.f,float(alpha));
        glDrawArrays(GL_TRIANGLES,0,3);
        if(!attach(GL_READ_FRAMEBUFFER,read,textures_[2])||!attach(GL_DRAW_FRAMEBUFFER,draw,destination))return false;
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glBlitFramebuffer(0,0,w,h,x,y,x+w,y+h,GL_COLOR_BUFFER_BIT,GL_NEAREST);
        return true;
    }

    void release() {
        if(program_)glDeleteProgram(program_);
        glDeleteTextures(GLsizei(textures_.size()),textures_.data());
        abandon();
    }
    void abandon() {
        program_=0;
        textures_={};
        sizes_={};
    }

private:
    static GLuint compile(GLenum type,const char* source) {
        const GLuint shader=glCreateShader(type);
        if(!shader)return 0;
        glShaderSource(shader,1,&source,nullptr);
        glCompileShader(shader);
        GLint compiled=0;
        glGetShaderiv(shader,GL_COMPILE_STATUS,&compiled);
        if(compiled)return shader;
        glDeleteShader(shader);
        return 0;
    }
    static std::array<float,maxRadius+1> kernel(double sigma,int radius) {
        std::array<float,maxRadius+1> weights{};
        if(sigma==0.){
            weights[0]=1.f;
            return weights;
        }
        if(sigma<2.){
            double total=1.;
            weights[0]=1.f;
            for(int i=1;i<=radius;++i){
                const double weight=std::exp(-.5*i*i/(sigma*sigma));
                weights[i]=float(weight);
                total+=2.*weight;
            }
            for(auto& weight:weights)weight=float(weight/total);
            return weights;
        }
        // Convolve the same three windows as the CPU filter into a symmetric kernel.
        const int window=liveshell_canvas_blur::boxWidth(sigma);
        const int near=(window-1)/2,far=window/2;
        const float normalization=1.f/float(window*window*(2*far+1));
        for(int a=-near;a<=far;++a)
            for(int b=-far;b<=near;++b)
                for(int c=-far;c<=far;++c)
                    if(a+b+c>=0)weights[a+b+c]+=1.f;
        for(auto& weight:weights)weight*=normalization;
        return weights;
    }
    static bool attach(GLenum target,GLuint framebuffer,GLuint texture) {
        glBindFramebuffer(target,framebuffer);
        glFramebufferTexture2D(target,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
        return glCheckFramebufferStatus(target)==GL_FRAMEBUFFER_COMPLETE;
    }
    void prepareTexture(unsigned i,int width,int height,GLint format,GLenum channels,GLenum type,const void* pixels) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D,textures_[i]);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
        glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH,0);
        glPixelStorei(GL_UNPACK_SKIP_PIXELS,0);
        glPixelStorei(GL_UNPACK_SKIP_ROWS,0);
        const std::array<int,2> extent{width,height};
        if(sizes_[i]!=extent){
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,i==2?GL_NEAREST:GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,i==2?GL_NEAREST:GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_BORDER);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_BORDER);
            glTexImage2D(GL_TEXTURE_2D,0,format,width,height,0,channels,type,pixels);
            sizes_[i]=extent;
        }else if(pixels)glTexSubImage2D(GL_TEXTURE_2D,0,0,0,width,height,channels,type,pixels);
    }
    GLuint program_=0;
    std::array<GLuint,3> textures_{};
    std::array<std::array<int,2>,3> sizes_{};
};

} // namespace liveshell_web
