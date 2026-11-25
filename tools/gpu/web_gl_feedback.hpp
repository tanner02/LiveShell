// WebGL2 transform feedback for the standalone GPU helper. GPL-3.0.
#pragma once

namespace liveshell_web {

inline void WebGLRenderer::destroyFeedback() noexcept {
    auto& current=feedbacks_.at(feedbackId_);
    if(current.program&&!current.paused) {
        glEndTransformFeedback();
        current.program=0;
    }
    for(const auto& [id,capture]:feedbacks_) {
        if(!capture.program||feedbackRestartOnResume_)continue;
        glBindTransformFeedback(GL_TRANSFORM_FEEDBACK,capture.name);
        glUseProgram(programs_.at(capture.program).name);
        glEndTransformFeedback();
    }
    glBindTransformFeedback(GL_TRANSFORM_FEEDBACK,0);
    for(const auto& [id,capture]:feedbacks_)if(id)glDeleteTransformFeedbacks(1,&capture.name);
}

// Mesa D3D12 can restart a paused stream at byte zero. End that driver's
// paused stream and resume with ranges starting after the recorded vertices.
inline void WebGLRenderer::setFeedbackOffsets(const Feedback& capture,bool append) {
    const auto& program=programs_.at(capture.program);
    for(GLuint slot=0;slot<program.feedbackStreams;++slot) {
        const auto& range=capture.ranges[slot];
        const auto& buffer=buffers_.at(range.id);
        const auto bytes=range.length?range.length:buffer.size;
        const auto written=capture.vertices*program.feedbackStrides[slot];
        if(append&&written<bytes&&bytes-written>=4) {
            glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER,slot,buffer.name,range.offset+written,
                (bytes-written)&~std::size_t(3));
        } else if(range.length) {
            glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER,slot,buffer.name,range.offset,range.length);
        } else {
            glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER,slot,buffer.name);
        }
    }
    const auto* buffer=find(buffers_,feedbackBuffer_);
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER,buffer?buffer->name:0);
}

inline bool WebGLRenderer::feedbackActive(Id program) const {
    return std::any_of(feedbacks_.begin(),feedbacks_.end(),[program](const auto& entry){
        return entry.second.program&&(!program||entry.second.program==program);
    });
}

inline bool WebGLRenderer::feedbackBound(Id id) const {
    if(!id||!feedbackBindingCount_)return false;
    const auto& ranges=feedbacks_.at(feedbackId_).ranges;
    return std::any_of(ranges.begin(),ranges.end(),[id](const auto& range){return range.id==id;});
}

inline bool WebGLRenderer::detachFeedbackBuffer(Id id) {
    const auto contains=[id](const Feedback& feedback){
        return std::any_of(feedback.ranges.begin(),feedback.ranges.end(),
            [id](const auto& range){return range.id==id;});
    };
    // A paused capture still owns its output buffers. Binding another
    // object to detach its slots is possible only while capture is paused.
    const auto& current=feedbacks_.at(feedbackId_);
    for(const auto& [objectId,capture]:feedbacks_)
        if(contains(capture)&&(capture.program||(current.program&&!current.paused&&objectId!=feedbackId_)))
            return false;
    bool changed=false;
    for(auto& [objectId,capture]:feedbacks_) {
        if(!contains(capture))continue;
        glBindTransformFeedback(GL_TRANSFORM_FEEDBACK,capture.name);
        for(GLuint slot=0;slot<feedbackBindingCount_;++slot) {
            auto& range=capture.ranges[slot];
            if(range.id!=id)continue;
            glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER,slot,0);
            range={};
        }
        changed=true;
    }
    if(changed) {
        glBindTransformFeedback(GL_TRANSFORM_FEEDBACK,current.name);
        const auto* buffer=find(buffers_,feedbackBuffer_);
        glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER,buffer?buffer->name:0);
        if(const auto error=glGetError();error!=GL_NO_ERROR) {
            fail(error);
            return false;
        }
    }
    return true;
}

inline bool WebGLRenderer::canCapture(const Program& program,GLenum mode,bool indexed,std::size_t vertices) const {
    const auto& capture=feedbacks_.at(feedbackId_);
    if(indexed||mode!=capture.mode||program_!=capture.program)return false;
    for(GLuint slot=0;slot<program.feedbackStreams;++slot) {
        const auto& range=capture.ranges[slot];
        const auto buffer=buffers_.find(range.id);
        if(buffer==buffers_.end()||range.offset>buffer->second.size)return false;
        const auto available=buffer->second.size-range.offset;
        if(range.length>available)return false;
        const auto capacity=(range.length?range.length:available)/program.feedbackStrides[slot];
        if(capture.vertices>capacity||vertices>capacity-capture.vertices)return false;
    }
    return true;
}

inline unsigned webGLFeedbackComponents(GLenum type) {
    switch(type) {
    case GL_FLOAT:case GL_INT:case GL_UNSIGNED_INT:case GL_BOOL:return 1;
    case GL_FLOAT_VEC2:case GL_INT_VEC2:case GL_UNSIGNED_INT_VEC2:case GL_BOOL_VEC2:return 2;
    case GL_FLOAT_VEC3:case GL_INT_VEC3:case GL_UNSIGNED_INT_VEC3:case GL_BOOL_VEC3:return 3;
    case GL_FLOAT_VEC4:case GL_INT_VEC4:case GL_UNSIGNED_INT_VEC4:case GL_BOOL_VEC4:case GL_FLOAT_MAT2:return 4;
    case GL_FLOAT_MAT2x3:case GL_FLOAT_MAT3x2:return 6;
    case GL_FLOAT_MAT2x4:case GL_FLOAT_MAT4x2:return 8;
    case GL_FLOAT_MAT3:return 9;
    case GL_FLOAT_MAT3x4:case GL_FLOAT_MAT4x3:return 12;
    case GL_FLOAT_MAT4:return 16;
    default:return 0;
    }
}

inline bool WebGLRenderer::reflectFeedback(Program& program) {
    program.feedbackStrides={};
    program.feedbackStreams=0;
    GLint count=0,mode=0;
    glGetProgramiv(program.name,GL_TRANSFORM_FEEDBACK_VARYINGS,&count);
    if(!count||!feedbackBindingCount_)return true;
    glGetProgramiv(program.name,GL_TRANSFORM_FEEDBACK_BUFFER_MODE,&mode);
    const bool separate=mode==GL_SEPARATE_ATTRIBS;
    if(count<0||count>feedbackVaryingLimit||(separate&&GLuint(count)>feedbackBindingCount_))return false;
    for(GLint i=0;i<count;++i) {
        std::array<GLchar,uniformNameLimit+1> name{};
        GLsizei length=0,size=0;
        GLenum type=0;
        glGetTransformFeedbackVarying(program.name,GLuint(i),GLsizei(name.size()),&length,&size,&type,name.data());
        const auto components=webGLFeedbackComponents(type);
        if(!components||size<1||std::uint64_t(size)*components*4>bufferLimit)return false;
        auto& stride=program.feedbackStrides[separate?i:0];
        stride+=std::size_t(size)*components*4;
        if(stride>bufferLimit)return false;
    }
    program.feedbackStreams=separate?GLuint(count):1;
    return true;
}

inline JSValue WebGLRenderer::describeFeedback(const Call& call,const Program& program) {
    GLint count=0;
    if(program.linked)glGetProgramiv(program.name,GL_TRANSFORM_FEEDBACK_VARYINGS,&count);
    const auto index=call.en(1);
    if(index>=GLuint(count)){fail(GL_INVALID_VALUE);return JS_NULL;}
    ActiveVariable info;
    glGetTransformFeedbackVarying(program.name,index,GLsizei(info.name.size()),&info.length,&info.size,&info.type,
        info.name.data());
    if(info.length<1||info.length>=GLsizei(info.name.size()))return JS_NULL;
    JSValue result=JS_NewObject(call.ctx);
    if(JS_IsException(result))return result;
    JSValue name=JS_NewStringLen(call.ctx,info.name.data(),std::size_t(info.length));
    if(JS_IsException(name)||JS_SetPropertyStr(call.ctx,result,"name",name)<0||
        JS_SetPropertyStr(call.ctx,result,"size",JS_NewInt32(call.ctx,info.size))<0||
        JS_SetPropertyStr(call.ctx,result,"type",JS_NewUint32(call.ctx,info.type))<0) {
        JS_FreeValue(call.ctx,result);
        return JS_EXCEPTION;
    }
    return result;
}

inline JSValue WebGLRenderer::feedback(std::string_view op,const Call& call) {
    if(op=="isTransformFeedback") {
        const auto id=call.en(0);
        const auto* object=find(feedbacks_,id);
        return JS_NewBool(call.ctx,object&&id&&glIsTransformFeedback(object->name));
    }
    if(!feedbackBindingCount_) {
        fail();
        return op=="createTransformFeedback"?JS_NULL:JS_UNDEFINED;
    }
    if(op=="createTransformFeedback") {
        if(!canCreate()){fail(GL_OUT_OF_MEMORY);return JS_NULL;}
        GLuint name=0;
        glGenTransformFeedbacks(1,&name);
        if(!name)return JS_NULL;
        const auto id=next_++;
        feedbacks_.emplace(id,Feedback{name});
        return JS_NewUint32(call.ctx,id);
    }
    auto& current=feedbacks_.at(feedbackId_);
    if(op=="bindTransformFeedback") {
        if(call.en(0)!=GL_TRANSFORM_FEEDBACK)return fail(GL_INVALID_ENUM);
        const auto id=call.null(1)?0:call.en(1);
        const auto* object=find(feedbacks_,id);
        if(!object||(current.program&&!current.paused))return fail();
        glBindTransformFeedback(GL_TRANSFORM_FEEDBACK,object->name);
        if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
        feedbackId_=id;
        return JS_UNDEFINED;
    }
    if(op=="deleteTransformFeedback") {
        if(call.null(0))return JS_UNDEFINED;
        const auto id=call.en(0);
        const auto* object=find(feedbacks_,id);
        if(!object||!id)return JS_UNDEFINED;
        if(object->program)return fail();
        glDeleteTransformFeedbacks(1,&object->name);
        if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
        feedbacks_.erase(id);
        if(feedbackId_==id)feedbackId_=0;
        return JS_NewBool(call.ctx,true);
    }
    if(op=="beginTransformFeedback") {
        const auto mode=call.en(0);
        if(mode!=GL_POINTS&&mode!=GL_LINES&&mode!=GL_TRIANGLES)return fail(GL_INVALID_ENUM);
        const auto* program=find(programs_,program_);
        if(current.program||!program||!program->linked||!program->feedbackStreams)return fail();
        for(std::size_t slot=0;slot<current.ranges.size();++slot) {
            const auto& range=current.ranges[slot];
            if(!range.id) {
                if(slot<program->feedbackStreams)return fail();
                continue;
            }
            if(std::any_of(current.ranges.begin(),current.ranges.begin()+slot,
                [&range](const auto& seen){return seen.id==range.id;}))return fail();
        }
        glBeginTransformFeedback(mode);
        if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
        current.program=program_;
        current.mode=mode;
        current.vertices=0;
        return JS_UNDEFINED;
    }
    if(!current.program)return fail();
    if(op=="pauseTransformFeedback") {
        if(current.paused)return fail();
        if(feedbackRestartOnResume_)glEndTransformFeedback();
        else glPauseTransformFeedback();
    } else if(op=="resumeTransformFeedback") {
        if(!current.paused||program_!=current.program)return fail();
        if(feedbackRestartOnResume_) {
            setFeedbackOffsets(current,true);
            if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
            glBeginTransformFeedback(current.mode);
        } else glResumeTransformFeedback();
    } else if(op=="endTransformFeedback") {
        if(current.paused&&program_!=current.program)return fail();
        if(!current.paused||!feedbackRestartOnResume_)glEndTransformFeedback();
    } else return fail();
    if(const auto error=glGetError();error!=GL_NO_ERROR)return fail(error);
    current.paused=op=="pauseTransformFeedback";
    if(op=="endTransformFeedback") {
        if(feedbackRestartOnResume_)setFeedbackOffsets(current,false);
        current.program=0;
    }
    return JS_UNDEFINED;
}

} // namespace liveshell_web
