// main.cpp
// Worm game prototype with normal mapping on segments.
// Dependencies: GLFW, GLAD, GLM, stb_image

#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <vector>
#include <iostream>
#include <cmath>
#include <string>
#include <fstream>
#include <sstream>

#define STB_IMAGE_IMPLEMENTATION
#include "stb/stb_image.h"

// ----- Shader sources (embedded) -----
const char* vertexShaderSrc = R"glsl(
#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec2 aTex;
layout(location = 3) in vec3 aTangent;

uniform mat4 model;
uniform mat4 view;
uniform mat4 projection;

out vec2 TexCoord;
out vec3 FragPos;
out mat3 TBN;

void main() {
    // Compute world-space attributes
    vec3 T = normalize(mat3(model) * aTangent);
    vec3 N = normalize(mat3(model) * aNormal);
    vec3 B = cross(N, T);
    TBN = mat3(T, B, N);

    FragPos = vec3(model * vec4(aPos, 1.0));
    TexCoord = aTex;
    gl_Position = projection * view * vec4(FragPos, 1.0);
}
)glsl";

const char* fragmentShaderSrc = R"glsl(
#version 330 core
in vec2 TexCoord;
in vec3 FragPos;
in mat3 TBN;

out vec4 FragColor;

uniform sampler2D diffuseMap;
uniform sampler2D normalMap;

uniform vec3 lightPos;
uniform vec3 viewPos;

uniform vec3 lightColor;
uniform vec3 objectColor;

void main() {
    // Sample normal from normal map (tangent space)
    vec3 sampledNormal = texture(normalMap, TexCoord).rgb;
    sampledNormal = sampledNormal * 2.0 - 1.0; // map from [0,1] to [-1,1]
    vec3 N = normalize(TBN * sampledNormal);

    // Lighting (Blinn-Phong)
    vec3 L = normalize(lightPos - FragPos);
    vec3 V = normalize(viewPos - FragPos);
    vec3 H = normalize(L + V);

    float diff = max(dot(N, L), 0.0);
    float spec = 0.0;
    if (diff > 0.0) {
        spec = pow(max(dot(N, H), 0.0), 32.0);
    }

    vec3 albedo = texture(diffuseMap, TexCoord).rgb;
    vec3 ambient = 0.1 * albedo * lightColor;
    vec3 diffuse = diff * albedo * lightColor;
    vec3 specular = spec * lightColor * vec3(0.8);

    vec3 result = ambient + diffuse + specular;
    FragColor = vec4(result, 1.0);
}
)glsl";

// ----- Utilities: shader compile / program -----
GLuint compileShader(GLenum type, const char* src) {
    GLuint id = glCreateShader(type);
    glShaderSource(id, 1, &src, nullptr);
    glCompileShader(id);
    GLint ok; glGetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024]; glGetShaderInfoLog(id, 1024, nullptr, log);
        std::cerr << "Shader compile error: " << log << std::endl;
    }
    return id;
}
GLuint createProgram(const char* vsSrc, const char* fsSrc) {
    GLuint vs = compileShader(GL_VERTEX_SHADER, vsSrc);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fsSrc);
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs); glAttachShader(prog, fs);
    glLinkProgram(prog);
    GLint ok; glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[1024]; glGetProgramInfoLog(prog, 1024, nullptr, log);
        std::cerr << "Program link error: " << log << std::endl;
    }
    glDeleteShader(vs); glDeleteShader(fs);
    return prog;
}

// ----- Mesh generation: UV sphere with tangent calculation -----
struct Mesh {
    std::vector<float> vertices; // pos(3), normal(3), uv(2), tangent(3)
    std::vector<unsigned int> indices;
    GLuint VAO = 0, VBO = 0, EBO = 0;
};

void generateUVSphere(Mesh& m, float radius, int sectorCount, int stackCount) {
    m.vertices.clear();
    m.indices.clear();
    struct VertexTmp { glm::vec3 pos; glm::vec3 normal; glm::vec2 uv; glm::vec3 tangent; };
    std::vector<VertexTmp> tmp;

    for (int i = 0;i <= stackCount;++i) {
        float stackAngle = glm::pi<float>() / 2 - i * (glm::pi<float>() / stackCount);
        float xy = radius * cosf(stackAngle);
        float z = radius * sinf(stackAngle);
        for (int j = 0;j <= sectorCount;++j) {
            float sectorAngle = j * (2 * glm::pi<float>() / sectorCount);
            float x = xy * cosf(sectorAngle);
            float y = xy * sinf(sectorAngle);
            glm::vec3 pos(x, y, z);
            glm::vec3 normal = glm::normalize(pos);
            glm::vec2 uv((float)j / sectorCount, (float)i / stackCount);
            tmp.push_back({ pos, normal, uv, glm::vec3(0.0f) });
        }
    }
    // indices
    for (int i = 0;i < stackCount;i++) {
        int k1 = i * (sectorCount + 1);
        int k2 = k1 + sectorCount + 1;
        for (int j = 0;j < sectorCount;j++) {
            if (i != 0) {
                m.indices.push_back(k1 + j);
                m.indices.push_back(k2 + j);
                m.indices.push_back(k1 + j + 1);
            }
            if (i != (stackCount - 1)) {
                m.indices.push_back(k1 + j + 1);
                m.indices.push_back(k2 + j);
                m.indices.push_back(k2 + j + 1);
            }
        }
    }
    // compute tangents per triangle
    std::vector<glm::vec3> tanAccum(tmp.size(), glm::vec3(0.0f));
    for (size_t i = 0; i + 2 < m.indices.size(); i += 3) {
        unsigned int i0 = m.indices[i], i1 = m.indices[i + 1], i2 = m.indices[i + 2];
        glm::vec3& p0 = tmp[i0].pos, & p1 = tmp[i1].pos, & p2 = tmp[i2].pos;
        glm::vec2& uv0 = tmp[i0].uv, & uv1 = tmp[i1].uv, & uv2 = tmp[i2].uv;
        glm::vec3 edge1 = p1 - p0;
        glm::vec3 edge2 = p2 - p0;
        glm::vec2 dUV1 = uv1 - uv0;
        glm::vec2 dUV2 = uv2 - uv0;
        float f = (dUV1.x * dUV2.y - dUV2.x * dUV1.y);
        float r = (fabs(f) < 1e-6f) ? 0.0f : 1.0f / f;
        glm::vec3 tangent(0.0f);
        if (r != 0.0f) tangent = r * (edge1 * dUV2.y - edge2 * dUV1.y);
        tanAccum[i0] += tangent;
        tanAccum[i1] += tangent;
        tanAccum[i2] += tangent;
    }
    // pack into vertices (pos, normal, uv, tangent)
    for (size_t i = 0;i < tmp.size();++i) {
        glm::vec3 t = glm::normalize(tanAccum[i]);
        m.vertices.push_back(tmp[i].pos.x); m.vertices.push_back(tmp[i].pos.y); m.vertices.push_back(tmp[i].pos.z);
        m.vertices.push_back(tmp[i].normal.x); m.vertices.push_back(tmp[i].normal.y); m.vertices.push_back(tmp[i].normal.z);
        m.vertices.push_back(tmp[i].uv.x); m.vertices.push_back(tmp[i].uv.y);
        m.vertices.push_back(t.x); m.vertices.push_back(t.y); m.vertices.push_back(t.z);
    }
}

void setupMesh(Mesh& m) {
    glGenVertexArrays(1, &m.VAO);
    glGenBuffers(1, &m.VBO);
    glGenBuffers(1, &m.EBO);
    glBindVertexArray(m.VAO);
    glBindBuffer(GL_ARRAY_BUFFER, m.VBO);
    glBufferData(GL_ARRAY_BUFFER, m.vertices.size() * sizeof(float), m.vertices.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.EBO);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, m.indices.size() * sizeof(unsigned int), m.indices.data(), GL_STATIC_DRAW);

    // layout: pos(3), normal(3), uv(2), tangent(3)
    GLsizei stride = (3 + 3 + 2 + 3) * sizeof(float);
    GLuint attrib = 0;
    glEnableVertexAttribArray(0); // pos
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, (void*)(0));
    glEnableVertexAttribArray(1); // normal
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride, (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2); // uv
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, (void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(3); // tangent
    glVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, stride, (void*)(8 * sizeof(float)));

    glBindVertexArray(0);
}

// ----- Texture loader (stb_image) -----
GLuint loadTexture(const char* path, bool srgb = false) {
    int w, h, n;
    stbi_set_flip_vertically_on_load(true);
    unsigned char* data = stbi_load(path, &w, &h, &n, 3);
    if (!data) {
        std::cerr << "Failed to load texture: " << path << std::endl;
        return 0;
    }
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    GLenum internal = srgb ? GL_SRGB8 : GL_RGB8;
    glTexImage2D(GL_TEXTURE_2D, 0, internal, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, data);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    stbi_image_free(data);
    return tex;
}

// ----- Simple camera & input -----
int winW = 1280, winH = 720;
float lastX = winW / 2.0f, lastY = winH / 2.0f;

struct Camera {
    glm::vec3 pos{ 0.0f, 2.0f, 8.0f };
    glm::vec3 target{ 0.0f, 0.0f, 0.0f };
} camera;

bool keys[1024];

void key_callback(GLFWwindow* window, int key, int scancode, int action, int mods) {
    if (key >= 0 && key < 1024) {
        if (action == GLFW_PRESS) keys[key] = true;
        if (action == GLFW_RELEASE) keys[key] = false;
    }
    if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS) glfwSetWindowShouldClose(window, true);
}

// ----- Worm logic (segmented follow) -----
struct Segment { glm::vec3 pos; glm::vec3 dir; float radius; };
std::vector<Segment> worm;
glm::vec3 headDir(0.0f, 0.0f, -1.0f);
float headSpeed = 3.0f; // units per second
float steerSpeed = glm::radians(90.0f); // degrees per sec to radians
const float segmentSpacing = 0.6f;

void initWorm(int segments) {
    worm.clear();
    glm::vec3 start(0.0f, 0.0f, 0.0f);
    for (int i = 0;i < segments;i++) {
        worm.push_back({ start + (float)i * -segmentSpacing * headDir, headDir, 0.4f });
    }
}

// simple follow: head moves by velocity; each segment moves to previous segment's old position interpolated
void updateWorm(float dt) {
    // control input
    if (keys[GLFW_KEY_A] || keys[GLFW_KEY_LEFT]) {
        // rotate left
        float ang = steerSpeed * dt;
        glm::mat4 rot = glm::rotate(glm::mat4(1.0f), ang, glm::vec3(0, 1, 0));
        headDir = glm::vec3(rot * glm::vec4(headDir, 0.0f));
    }
    if (keys[GLFW_KEY_D] || keys[GLFW_KEY_RIGHT]) {
        float ang = -steerSpeed * dt;
        glm::mat4 rot = glm::rotate(glm::mat4(1.0f), ang, glm::vec3(0, 1, 0));
        headDir = glm::vec3(rot * glm::vec4(headDir, 0.0f));
    }
    // move head
    worm[0].dir = glm::normalize(headDir);
    worm[0].pos += worm[0].dir * headSpeed * dt;

    // segments follow: maintain spacing along chain
    for (size_t i = 1;i < worm.size();++i) {
        glm::vec3 dirToPrev = worm[i - 1].pos - worm[i].pos;
        float dist = glm::length(dirToPrev);
        if (dist > 1e-5f) {
            glm::vec3 desired = worm[i].pos + dirToPrev * ((dist - segmentSpacing) / dist);
            worm[i].pos = desired;
            worm[i].dir = glm::normalize(dirToPrev);
        }
    }
}

// ----- main -----
int main() {
    if (!glfwInit()) return -1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    GLFWwindow* window = glfwCreateWindow(winW, winH, "Worm Normal Map Prototype", NULL, NULL);
    if (!window) { glfwTerminate(); return -1; }
    glfwMakeContextCurrent(window);
    glfwSetKeyCallback(window, key_callback);

    if (!gladLoadGLLoader((GLADloadproc)glfwGetProcAddress)) {
        std::cerr << "Failed to init GLAD\n"; return -1;
    }
    glEnable(GL_DEPTH_TEST);

    GLuint program = createProgram(vertexShaderSrc, fragmentShaderSrc);

    // create sphere mesh for segment
    Mesh sphere;
    generateUVSphere(sphere, 1.0f, 36, 18);
    setupMesh(sphere);

    // load textures
    GLuint diffuse = loadTexture("Libraries/resources/worm_diffuse.png");
    GLuint normal = loadTexture("Libraries/resources/worm_normal.png");
    if (!diffuse || !normal) {
        std::cerr << "Warning: textures not found. Normal mapping may not be visible.\n";
    }

    // uniforms
    glUseProgram(program);
    glUniform1i(glGetUniformLocation(program, "diffuseMap"), 0);
    glUniform1i(glGetUniformLocation(program, "normalMap"), 1);

    // initialize worm
    initWorm(12);

    // timing
    double lastTime = glfwGetTime();
    while (!glfwWindowShouldClose(window)) {
        double now = glfwGetTime();
        float dt = (float)(now - lastTime);
        lastTime = now;

        // input & update
        glfwPollEvents();
        updateWorm(dt);

        // camera (simple follow)
        glm::vec3 camPos = worm[0].pos + glm::vec3(0.0f, 3.0f, 8.0f);
        glm::mat4 view = glm::lookAt(camPos, worm[0].pos, glm::vec3(0, 1, 0));
        glm::mat4 proj = glm::perspective(glm::radians(60.0f), (float)winW / winH, 0.1f, 100.0f);

        glClearColor(0.15f, 0.18f, 0.22f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

        glUseProgram(program);
        glUniform3fv(glGetUniformLocation(program, "lightPos"), 1, glm::value_ptr(glm::vec3(5.0f, 8.0f, 5.0f)));
        glUniform3fv(glGetUniformLocation(program, "viewPos"), 1, glm::value_ptr(camPos));
        glUniform3fv(glGetUniformLocation(program, "lightColor"), 1, glm::value_ptr(glm::vec3(1.0f)));
        glUniformMatrix4fv(glGetUniformLocation(program, "view"), 1, GL_FALSE, glm::value_ptr(view));
        glUniformMatrix4fv(glGetUniformLocation(program, "projection"), 1, GL_FALSE, glm::value_ptr(proj));

        // bind textures
        glActiveTexture(GL_TEXTURE0); glBindTexture(GL_TEXTURE_2D, diffuse);
        glActiveTexture(GL_TEXTURE1); glBindTexture(GL_TEXTURE_2D, normal);

        glBindVertexArray(sphere.VAO);

        // draw each segment (scaled to radius and positioned)
        for (size_t i = 0;i < worm.size();++i) {
            glm::mat4 model(1.0f);
            model = glm::translate(model, worm[i].pos);
            model = glm::scale(model, glm::vec3(worm[i].radius));
            glUniformMatrix4fv(glGetUniformLocation(program, "model"), 1, GL_FALSE, glm::value_ptr(model));
            glDrawElements(GL_TRIANGLES, (GLsizei)sphere.indices.size(), GL_UNSIGNED_INT, 0);
        }

        glBindVertexArray(0);

        glfwSwapBuffers(window);
    }

    // cleanup
    glfwTerminate();
    return 0;
}
