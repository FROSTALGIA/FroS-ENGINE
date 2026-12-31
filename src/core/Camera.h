#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cmath>

class Camera {
public:
    glm::vec3 Position = glm::vec3(0.0f, 3.0f, 8.0f);
    glm::vec3 Front = glm::vec3(0.0f, 0.0f, -1.0f);
    glm::vec3 Up = glm::vec3(0.0f, 1.0f, 0.0f);

    float Yaw = -90.0f;
    float Pitch = 0.0f;
    float Speed = 5.0f;
    float Sensitivity = 0.1f;
    float Fov = 60.0f;
    float NearZ = 0.1f;
    float FarZ = 1000.0f;

    bool firstMouse = true;
    double lastX = 0.0, lastY = 0.0;

    glm::mat4 GetViewMatrix() const {
        return glm::lookAt(Position, Position + Front, Up);
    }
    glm::mat4 GetProjectionMatrix(float aspect) const {
        return glm::perspectiveRH_ZO(glm::radians(Fov), aspect, NearZ, FarZ);
    }

    void Update(GLFWwindow* window, float deltaTime, bool blockInput = false, float wheelDelta = 0.0f) {
        if (blockInput) { firstMouse = true; return; }

        if (std::abs(wheelDelta) > 1e-5f) {
            float factor = std::pow(1.15f, wheelDelta);
            Speed = std::clamp(Speed * factor, 0.5f, 100.0f);
        }

        glm::vec3 front;
        front.x = cos(glm::radians(Yaw)) * cos(glm::radians(Pitch));
        front.y = sin(glm::radians(Pitch));
        front.z = sin(glm::radians(Yaw)) * cos(glm::radians(Pitch));
        Front = glm::normalize(front);

        if (glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS) {
            double mx, my;
            glfwGetCursorPos(window, &mx, &my);
            if (firstMouse) { lastX = mx; lastY = my; firstMouse = false; }
            float xoffset = (float)(mx - lastX) * Sensitivity;
            float yoffset = (float)(lastY - my) * Sensitivity;
            lastX = mx; lastY = my;
            Yaw += xoffset;
            Pitch = std::clamp(Pitch + yoffset, -89.0f, 89.0f);
        }
        else {
            firstMouse = true;
        }

        float velocity = Speed * deltaTime;
        bool rmb = glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS;
        if (rmb) {
            if (glfwGetKey(window, GLFW_KEY_W) == GLFW_PRESS) Position += Front * velocity;
            if (glfwGetKey(window, GLFW_KEY_S) == GLFW_PRESS) Position -= Front * velocity;
            if (glfwGetKey(window, GLFW_KEY_A) == GLFW_PRESS) Position -= glm::normalize(glm::cross(Front, Up)) * velocity;
            if (glfwGetKey(window, GLFW_KEY_D) == GLFW_PRESS) Position += glm::normalize(glm::cross(Front, Up)) * velocity;
            if (glfwGetKey(window, GLFW_KEY_SPACE) == GLFW_PRESS) Position += Up * velocity;
            if (glfwGetKey(window, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS) Position -= Up * velocity;
        }
    }
};