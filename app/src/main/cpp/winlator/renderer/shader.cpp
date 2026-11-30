#include "shader.hpp"
#include "egl.hpp"

#define LOG_TAG "Shader"
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

static bool compileStage(GLuint shaderId, const char *source) {
    glShaderSource(shaderId, 1, &source, nullptr);
    glCompileShader(shaderId);

    GLint status = GL_FALSE;
    glGetShaderiv(shaderId, GL_COMPILE_STATUS, &status);
    if (status != GL_TRUE) {
        char log[1024] = {0};
        glGetShaderInfoLog(shaderId, sizeof(log) - 1, nullptr, log);
        LOGE("Shader compile failed: %s", log);
        return false;
    }
    return true;
}

Shader::Shader(const char *vertexShader, const char *fragmentShader) {
    programId = glCreateProgram();
    if (programId == 0) {
        LOGE("Failed to create GL program");
        return;
    }

    GLuint vertexShaderId = glCreateShader(GL_VERTEX_SHADER);
    GLuint fragmentShaderId = glCreateShader(GL_FRAGMENT_SHADER);
    if (vertexShaderId == 0 || fragmentShaderId == 0) {
        LOGE("Failed to allocate GL shader objects");
        if (vertexShaderId != 0) glDeleteShader(vertexShaderId);
        if (fragmentShaderId != 0) glDeleteShader(fragmentShaderId);
        glDeleteProgram(programId);
        programId = 0;
        return;
    }

    bool compiled = compileStage(vertexShaderId, vertexShader) && compileStage(fragmentShaderId, fragmentShader);
    if (compiled) {
        glAttachShader(programId, vertexShaderId);
        glAttachShader(programId, fragmentShaderId);
        glLinkProgram(programId);
    }

    GLint linked = GL_FALSE;
    if (compiled)
        glGetProgramiv(programId, GL_LINK_STATUS, &linked);
    if (compiled && linked != GL_TRUE) {
        char log[1024] = {0};
        glGetProgramInfoLog(programId, sizeof(log) - 1, nullptr, log);
        LOGE("Program link failed: %s", log);
    }

    glDeleteShader(vertexShaderId);
    glDeleteShader(fragmentShaderId);

    if (!compiled || linked != GL_TRUE) {
        glDeleteProgram(programId);
        programId = 0;
        return;
    }

    GLint position = glGetAttribLocation(programId, "position");
    if (position < 0) {
        LOGE("Linked shader has no active position attribute");
        glDeleteProgram(programId);
        programId = 0;
        return;
    }
    attributeLocations["position"] = position;

    glGenBuffers(1, &bufferId);
    if (bufferId == 0) {
        LOGE("Failed to allocate shader vertex buffer");
        glDeleteProgram(programId);
        programId = 0;
        return;
    }

    glBindBuffer(GL_ARRAY_BUFFER, bufferId);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quads), quads, GL_STATIC_DRAW);
    GLenum error = glGetError();
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    if (error != GL_NO_ERROR) {
        LOGE("Failed to initialize shader vertex buffer (GL error 0x%x)", error);
        glDeleteBuffers(1, &bufferId);
        bufferId = 0;
        glDeleteProgram(programId);
        programId = 0;
        return;
    }

    valid = true;
}

void Shader::abandon() {
    programId = 0;
    bufferId = 0;
    valid = false;
    uniformLocations.clear();
    attributeLocations.clear();
}

Shader::~Shader() {
    if (programId != 0)
        glDeleteProgram(programId);
    if (bufferId != 0)
        glDeleteBuffers(1, &bufferId);
}

void Shader::use() {
    if (!valid)
        return;

    glUseProgram(programId);
    glBindBuffer(GL_ARRAY_BUFFER, bufferId);

    GLint position = attributeLocations["position"];
    glEnableVertexAttribArray(position);
    glVertexAttribPointer(position, 2, GL_FLOAT, false, 0, 0);
}

void Shader::disable() {
    if (!valid)
        return;

    glDisableVertexAttribArray(attributeLocations["position"]);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}

int Shader::getAttributeLoc(const std::string& name) {
    if (!valid)
        return -1;
    auto it = attributeLocations.find(name);
    return it != attributeLocations.end() ? it->second : -1;
}

int Shader::getUniformLoc(const std::string& name) {
    if (!valid)
        return -1;

    auto it = uniformLocations.find(name);
    if (it != uniformLocations.end())
        return it->second;

    int location = glGetUniformLocation(programId, name.c_str());
    uniformLocations[name] = location;
    return location;
}

DrawableShader::DrawableShader() : Shader(drawable_vert, drawable_frag) {
    if (!isValid())
        return;

    uniformLocations["viewSize"] = glGetUniformLocation(programId, "viewSize");
    uniformLocations["texture"] = glGetUniformLocation(programId, "texture");
    uniformLocations["xform"] = glGetUniformLocation(programId, "xform");
    uniformLocations["is_cursor"] = glGetUniformLocation(programId, "is_cursor");
    uniformLocations["swap_colors"] = glGetUniformLocation(programId, "swap_colors");
}
