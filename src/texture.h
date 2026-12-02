#pragma once

#include "appearance.h"

#include <array>
#include <vector>

namespace workshop {

struct PatternImage {
    int width = 0;
    int height = 0;
    // OpenGL 从底行开始读，RGB 紧密排列。
    std::vector<unsigned char> rgb;
};

const PatternImage* patternImage(Pattern pattern);
bool bindPattern(Pattern pattern);
std::array<double, 2> textureCoordinates(const std::array<double, 3>& localVertex,
                                         const std::array<double, 3>& localFaceNormal,
                                         int repeats);

} // namespace workshop
