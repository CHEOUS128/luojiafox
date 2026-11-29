// Linux renderer. The camera, venue file, piece geometry and inscriptions are
// shared with Windows. Retain terrain colour AND depth while only pieces move.
#pragma once
#include "platform/platform_util.h"
#include "arena/replay_projection.h"
#include "arena/replay_piece.h"
#include "arena/replay_role_ink.h"
#include "arena/arena_view.h"
#include <GL/gl.h>
#include <GL/glext.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace RoboGo::arena {
class GlArena {
    struct Mesh {
        GLuint vao{}, buffers[2]{}, atlas{};
        GLsizei count{};
        std::string failure;
        void Release() {
            glDeleteVertexArrays(1,&vao); glDeleteBuffers(2,buffers); glDeleteTextures(1,&atlas);
            *this={};
        }
    };
    struct Target {
        GLuint fbo{},color{},depth{};
        void Release() {
            glDeleteFramebuffers(1,&fbo); glDeleteTextures(1,&color); glDeleteRenderbuffers(1,&depth);
            *this={};
        }
        void Create(int w,int h) {
            glGenFramebuffers(1,&fbo); glBindFramebuffer(GL_FRAMEBUFFER,fbo);
            glGenTextures(1,&color); glBindTexture(GL_TEXTURE_2D,color);
            glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,color,0);
            glGenRenderbuffers(1,&depth); glBindRenderbuffer(GL_RENDERBUFFER,depth);
            glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,w,h);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,depth);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)
                throw std::runtime_error("场馆绘图缓存创建失败");
        }
    };
    struct Key {
        float yaw,tilt,sx,sy,ox,oy;
        Mode mode;
        bool operator==(const Key&) const = default;
    };
    static GLuint Shader(GLenum type,const char* source) {
        GLuint shader=glCreateShader(type);
        glShaderSource(shader,1,&source,nullptr); glCompileShader(shader);
        GLint ok{}; glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        if (!ok) {
            char log[512]{}; glGetShaderInfoLog(shader,sizeof(log),nullptr,log); glDeleteShader(shader);
            throw std::runtime_error(std::string("场馆着色器编译失败 ")+log);
        }
        return shader;
    }
    void PrepareProgram() {
        if (program_) return;
        static constexpr const char* vertex=R"(#version 330 core
layout(location=0) in vec3 position;
layout(location=1) in vec4 color;
layout(location=2) in vec2 uv;
uniform vec4 camera;
uniform vec4 projection;
uniform vec3 center;
uniform bool piece;
uniform vec2 inkSpan;
out vec4 vColor;
out vec2 vUv;
void main() {
    vec3 world=piece ? position+center : position/1024.0;
    float right=world.x*camera.x-world.z*camera.y;
    float forward=world.x*camera.y+world.z*camera.x;
    float up=world.y*camera.w-forward*camera.z;
    gl_Position=vec4(vec2(right,up)*projection.xy+projection.zw,
                     -(world.y*camera.z+forward*camera.w)/40.0,1.0);
    vColor=color;
    vUv=piece ? vec2(position.x*camera.x-position.z*camera.y,
                      position.x*camera.y+position.z*camera.x)/inkSpan+0.5 : uv;
})";
        static constexpr const char* fragment=R"(#version 330 core
in vec4 vColor;
in vec2 vUv;
uniform sampler2D image;
uniform bool piece;
uniform vec3 tint;
uniform vec3 inkColor;
out vec4 outColor;
void main() {
    if (!piece) {
        outColor=vec4(vColor.rgb*(vColor.a>0.5 ? texture(image,vUv).rgb : vec3(1)),1);
    } else {
        float shade=vColor.r;
        bool inside=all(greaterThanEqual(vUv,vec2(0))) && all(lessThanEqual(vUv,vec2(1)));
        float ink=shade>=0.999 && inside ? texture(image,vUv).r : 0.0;
        outColor=vec4(mix(tint*(shade>=0.999 ? 0.71 : shade),inkColor,ink),1);
    }
})";
        GLuint vs=Shader(GL_VERTEX_SHADER,vertex);
        GLuint fs{};
        try { fs=Shader(GL_FRAGMENT_SHADER,fragment); }
        catch (...) {glDeleteShader(vs); throw;}
        GLuint program=glCreateProgram();
        glAttachShader(program,vs); glAttachShader(program,fs); glLinkProgram(program);
        glDeleteShader(vs); glDeleteShader(fs);
        GLint ok{}; glGetProgramiv(program,GL_LINK_STATUS,&ok);
        if (!ok) {glDeleteProgram(program); throw std::runtime_error("场馆绘图程序连接失败");}
        program_=program;
        glGenVertexArrays(1,&piece_vao_); glBindVertexArray(piece_vao_);
        glGenBuffers(1,&piece_buffer_); glBindBuffer(GL_ARRAY_BUFFER,piece_buffer_);
        std::vector<pieces::Vertex> verts;
        for (int i=0;i<3;++i) {
            const auto& model=pieces::Models()[i];
            first_[i]=static_cast<GLint>(verts.size());
            count_[i]=static_cast<GLsizei>(model.triangles.size());
            verts.insert(verts.end(),model.triangles.begin(),model.triangles.end());
        }
        glBufferData(GL_ARRAY_BUFFER,verts.size()*sizeof(pieces::Vertex),verts.data(),GL_STATIC_DRAW);
        glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(pieces::Vertex),nullptr);
        glVertexAttribPointer(1,1,GL_FLOAT,GL_FALSE,sizeof(pieces::Vertex),reinterpret_cast<const void*>(3*sizeof(float)));
        glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
        glGenTextures(3,ink_);
        for (int i=0;i<3;++i) {
            std::array<unsigned char,1024> glyph{};
            for (size_t j=0;j<glyph.size();++j) {
                char ch=pieces::role_ink[i][j]; glyph[j]=static_cast<unsigned char>((ch<='9'?ch-'0':ch-'a'+10)*17);
            }
            glBindTexture(GL_TEXTURE_2D,ink_[i]);
            glTexImage2D(GL_TEXTURE_2D,0,GL_R8,32,32,0,GL_RED,GL_UNSIGNED_BYTE,glyph.data());
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR_MIPMAP_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            glGenerateMipmap(GL_TEXTURE_2D);
        }
        if (glGetError()!=GL_NO_ERROR) throw std::runtime_error("场馆绘图资源创建失败");
    }
    static void Load(Mesh& m,Mode mode) {
        namespace fsu=RoboGo::platform_util;
        const char* name=mode==Mode::Light ? "light.mesh" : "detailed.mesh";
        auto path=fsu::UserDirectory("XDG_DATA_HOME",".local/share")/"arena"/name;
        auto stream=fsu::OpenBinaryInput(fsu::PathToUtf8(path));
        if (!stream) stream=fsu::OpenBinaryInput(fsu::PathToUtf8(fsu::ExecutableDirectory()/"arena"/name));
        if (!stream) throw std::runtime_error(std::string("找不到 arena/")+name);
        struct Header { char magic[8]; uint32_t vertices,indices,w,h; } header{};
        stream.read(reinterpret_cast<char*>(&header),sizeof(header));
        if (!stream || memcmp(header.magic,"RMUF27V1",8) || !header.vertices || header.vertices>30000000 ||
            !header.indices || header.indices%3 || header.indices>30000000 ||
            !header.w || !header.h || header.w>4096 || header.h>4096) throw std::runtime_error("场馆文件头不正确");
        const size_t vb=size_t(header.vertices)*16, ib=size_t(header.indices)*4, tex=size_t(header.w)*header.h*4;
        stream.seekg(0,std::ios::end);
        if (stream.tellg()!=static_cast<std::streamoff>(sizeof(header)+vb+ib+tex))
            throw std::runtime_error("场馆文件长度不正确");
        stream.seekg(sizeof(header));
        std::vector<unsigned char> vertices(vb),pixels(tex);
        std::vector<uint32_t> indices(header.indices);
        stream.read(reinterpret_cast<char*>(vertices.data()),vb);
        stream.read(reinterpret_cast<char*>(indices.data()),ib);
        stream.read(reinterpret_cast<char*>(pixels.data()),tex);
        if (!stream || *std::max_element(indices.begin(),indices.end())>=header.vertices)
            throw std::runtime_error("场馆网格数据不正确");
        glGenVertexArrays(1,&m.vao); glBindVertexArray(m.vao);
        glGenBuffers(2,m.buffers);
        glBindBuffer(GL_ARRAY_BUFFER,m.buffers[0]); glBufferData(GL_ARRAY_BUFFER,vb,vertices.data(),GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,m.buffers[1]); glBufferData(GL_ELEMENT_ARRAY_BUFFER,ib,indices.data(),GL_STATIC_DRAW);
        glVertexAttribPointer(0,3,GL_SHORT,GL_FALSE,16,nullptr);
        glVertexAttribPointer(1,4,GL_UNSIGNED_BYTE,GL_TRUE,16,reinterpret_cast<const void*>(8));
        glVertexAttribPointer(2,2,GL_HALF_FLOAT,GL_FALSE,16,reinterpret_cast<const void*>(12));
        for (GLuint attr=0;attr<3;++attr) glEnableVertexAttribArray(attr);
        glGenTextures(1,&m.atlas); glBindTexture(GL_TEXTURE_2D,m.atlas);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,header.w,header.h,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels.data());
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        if (glGetError()!=GL_NO_ERROR) throw std::runtime_error("显卡无法装入场馆模型");
        m.count=static_cast<GLsizei>(header.indices);
    }
    static Key ViewKey(Mode mode,const NavCamera& nav,float w,float h) {
        auto p=ReplayProjection::ForCanvas(w,h,nav.yaw,nav.tilt,nav.zoom);
        auto offset=nav.OffsetNdc(w,h);
        return {nav.yaw,nav.tilt,p.sx,p.sy,offset.x,offset.y,mode};
    }
    GLint Uniform(const char* name) const {return glGetUniformLocation(program_,name);}
public:
    bool Available(Mode mode,std::string& status) {
        auto& mesh=meshes_[mode==Mode::Detailed?1:0];
        if (!mesh.count && mesh.failure.empty()) {
            try { PrepareProgram(); Load(mesh,mode); }
            catch (const std::exception& e) {mesh.Release(); mesh.failure=e.what();}
            glBindVertexArray(0);
        }
        status=mesh.failure;
        return mesh.count!=0;
    }
    GLuint Render(Mode mode,const NavCamera& nav,float w,float h,const std::vector<ReplayMarker>& markers) {
        const float scale=std::min({ImGui::GetIO().DisplayFramebufferScale.x,1920.f/w,1080.f/h});
        const int rw=std::max(1,int(std::round(w*scale))),rh=std::max(1,int(std::round(h*scale)));
        if (rw!=width_ || rh!=height_) {
            terrain_.Release(); composed_.Release(); key_.reset();
            try {terrain_.Create(rw,rh); composed_.Create(rw,rh);}
            catch (...) {terrain_.Release(); composed_.Release(); width_=height_=0; glBindFramebuffer(GL_FRAMEBUFFER,0); throw;}
            width_=rw; height_=rh;
        }
        auto& mesh=meshes_[mode==Mode::Detailed?1:0];
        const Key key=ViewKey(mode,nav,w,h);
        const float co=std::cos(nav.yaw),si=std::sin(nav.yaw);
        glViewport(0,0,rw,rh);
        glDisable(GL_SCISSOR_TEST); glDisable(GL_BLEND); glDisable(GL_CULL_FACE);
        glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(GL_TRUE);
        glUseProgram(program_); glActiveTexture(GL_TEXTURE0); glBindSampler(0,0);
        glUniform4f(Uniform("camera"),co,si,std::cos(nav.tilt),std::sin(nav.tilt));
        glUniform4f(Uniform("projection"),key.sx,key.sy,key.ox,key.oy);
        if (!key_ || *key_!=key) {
            glBindFramebuffer(GL_FRAMEBUFFER,terrain_.fbo);
            glClearColor(23.f/255,27.f/255,33.f/255,1); glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
            glUniform1i(Uniform("piece"),0); glUniform2f(Uniform("inkSpan"),1,1);
            glBindTexture(GL_TEXTURE_2D,mesh.atlas); glBindVertexArray(mesh.vao);
            glDrawElements(GL_TRIANGLES,mesh.count,GL_UNSIGNED_INT,nullptr);
            key_=key;
        }
        if (!markers.empty()) {
            glBindFramebuffer(GL_READ_FRAMEBUFFER,terrain_.fbo);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER,composed_.fbo);
            glBlitFramebuffer(0,0,rw,rh,0,0,rw,rh,GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT,GL_NEAREST);
            glUniform1i(Uniform("piece"),1); glBindVertexArray(piece_vao_);
            for (const auto& m:markers) {
                const size_t i=pieces::Index(m.number);
                auto inkspan=pieces::InkSize(pieces::Models()[i],co,si);
                const bool stale=m.age_seconds>=3;
                auto color=pieces::Tint(m.team,stale);
                glUniform2f(Uniform("inkSpan"),inkspan.x,inkspan.z);
                glUniform3f(Uniform("center"),(m.u-.5f)*28.f,m.floor_y,(m.v-.5f)*15.f);
                glUniform3f(Uniform("tint"),color.r,color.g,color.b);
                glUniform3f(Uniform("inkColor"),stale?.75f:.996f,stale?.77f:.976f,stale?.79f:.933f);
                glBindTexture(GL_TEXTURE_2D,ink_[i]);
                glDrawArrays(GL_TRIANGLES,first_[i],count_[i]);
            }
        }
        glBindFramebuffer(GL_FRAMEBUFFER,0); glBindVertexArray(0); glUseProgram(0); glDisable(GL_DEPTH_TEST);
        return markers.empty() ? terrain_.color : composed_.color;
    }
    std::optional<NavWorld> Pick(Mode mode,const NavCamera& nav,float w,float h,NavPoint cursor,bool& pending) const {
        pending=!key_ || *key_!=ViewKey(mode,nav,w,h);
        if (pending || cursor.x<0 || cursor.y<0 || cursor.x>=w || cursor.y>=h) return {};
        float depth=1;
        const int x=std::clamp(int(cursor.x*width_/w),0,width_-1);
        const int y=height_-1-std::clamp(int(cursor.y*height_/h),0,height_-1);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,terrain_.fbo);
        glReadPixels(x,y,1,1,GL_DEPTH_COMPONENT,GL_FLOAT,&depth);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,0);
        if (!(depth>=0 && depth<1)) return {};
        const float down=(cursor.y-nav.Project(w,h,false,{}).y)/NavCamera::PixelsPerMetre(w,h,nav.zoom);
        const float height=(.5f-depth)*80.f*std::cos(nav.tilt)-down*std::sin(nav.tilt);
        return nav.PickAtHeight(w,h,false,cursor,height);
    }
    void Discard(Mode mode,const std::string& message) {
        auto& mesh=meshes_[mode==Mode::Detailed?1:0];
        mesh.Release(); mesh.failure=message; key_.reset();
    }
    void Release() {
        for (auto& m:meshes_) m.Release();
        terrain_.Release(); composed_.Release(); glDeleteProgram(program_);
        glDeleteTextures(3,ink_); glDeleteVertexArrays(1,&piece_vao_); glDeleteBuffers(1,&piece_buffer_);
        *this={};
    }
private:
    Mesh meshes_[2];
    Target terrain_,composed_;
    std::optional<Key> key_;
    int width_{},height_{};
    GLuint program_{},piece_vao_{},piece_buffer_{},ink_[3]{};
    GLint first_[3]{};
    GLsizei count_[3]{};
};
}
