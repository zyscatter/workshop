#pragma once

#include <array>
#include <optional>

namespace workshop {

enum class Finish { Matte, Glossy };
enum class Pattern { None, Stripes, Checker };

struct Appearance {
    std::optional<std::array<unsigned char, 3>> color{};
    Finish finish = Finish::Matte;
    Pattern pattern = Pattern::None;
    int repeats = 2;
};

struct Light {
    std::array<double, 3> position{-4.0, 8.0, 4.0};
    double intensity = 1.0;
};

} // namespace workshop
