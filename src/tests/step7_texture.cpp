#include "../texture.h"
#include "render_fixture.h"
#include "step7_check.h"

#include <filesystem>

namespace {
using namespace workshop;

bool matchesSample(const PatternImage* image, Pattern pattern) {
    if (!image || image->width != 64 || image->height != 64 || image->rgb.size() != 64 * 64 * 3) return false;
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            const bool dark = pattern == Pattern::Stripes ? y % 32 < 8 : (x / 16 + y / 16) % 2 == 0;
            const int expected = dark ? 104 : 255;
            for (int channel = 0; channel < 3; ++channel) {
                if (image->rgb[(y * 64 + x) * 3 + channel] != expected) return false;
            }
        }
    }
    return true;
}

bool currentTextureMatches(const PatternImage& image) {
    GLint width = 0, height = 0;
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &width);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &height);
    if (width != image.width || height != image.height) return false;
    std::vector<unsigned char> pixels(image.rgb.size());
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGB, GL_UNSIGNED_BYTE, pixels.data());
    for (std::size_t i = 0; i < pixels.size(); ++i) {
        if (std::abs(int(pixels[i]) - int(image.rgb[i])) > 8) return false;
    }
    return true;
}

void testTextureContexts(const PatternImage& stripes, const PatternImage& checker) {
    const HDC previousDC = wglGetCurrentDC();
    const HGLRC previousContext = wglGetCurrentContext();
    {
        workshop::test::BitmapContext first;
        const bool firstReady = first.open();
        step7Expect(firstReady, "open first texture context");
        if (firstReady) {
            glPixelStorei(GL_UNPACK_ALIGNMENT, 8);
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 73);
            glPixelStorei(GL_UNPACK_SKIP_ROWS, 1);
            glPixelStorei(GL_UNPACK_SKIP_PIXELS, 2);
            step7Expect(bindPattern(Pattern::Stripes) && glIsEnabled(GL_TEXTURE_2D) &&
                        currentTextureMatches(stripes), "upload packaged stripes in the first context");
            GLint alignment = 0, rowLength = 0, skipRows = 0, skipPixels = 0;
            glGetIntegerv(GL_UNPACK_ALIGNMENT, &alignment);
            glGetIntegerv(GL_UNPACK_ROW_LENGTH, &rowLength);
            glGetIntegerv(GL_UNPACK_SKIP_ROWS, &skipRows);
            glGetIntegerv(GL_UNPACK_SKIP_PIXELS, &skipPixels);
            step7Expect(alignment == 8 && rowLength == 73 && skipRows == 1 && skipPixels == 2,
                        "texture upload preserves pixel unpack alignment, row length and skips");
            {
                workshop::test::BitmapContext second;
                const bool secondReady = second.open();
                step7Expect(secondReady, "open an independent texture context");
                if (secondReady) {
                    step7Expect(bindPattern(Pattern::Checker) && currentTextureMatches(checker),
                                "upload checker in a new context using cached bitmap pixels");
                }
            }
            const bool restored = wglMakeCurrent(first.dc, first.context) != FALSE;
            step7Expect(restored && currentTextureMatches(stripes), "second context preserves the first texture");
            if (restored) {
                GLint stripeName = 0, checkerName = 0, currentName = 0;
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &stripeName);
                const bool checkerBound = bindPattern(Pattern::Checker) && currentTextureMatches(checker);
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &checkerName);
                const bool stripesBound = bindPattern(Pattern::Stripes) && currentTextureMatches(stripes);
                glGetIntegerv(GL_TEXTURE_BINDING_2D, &currentName);
                step7Expect(checkerBound && stripesBound && stripeName != checkerName && currentName == stripeName,
                            "alternating pieces reuse separate resident stripe and checker textures");
                step7Expect(!bindPattern(Pattern::None) && !glIsEnabled(GL_TEXTURE_2D),
                            "no-pattern workpiece disables the previous texture");
            }
        }
    }
    if (previousContext) wglMakeCurrent(previousDC, previousContext);
}

} // namespace

void testStep7Texture() {
    using namespace workshop;
    step7Expect(patternImage(Pattern::None) == nullptr, "no pattern has no bitmap");
    const auto savedDirectory = std::filesystem::current_path();
    std::filesystem::current_path(std::filesystem::temp_directory_path());
    const auto* stripes = patternImage(Pattern::Stripes);
    const auto* checker = patternImage(Pattern::Checker);
    std::filesystem::current_path(savedDirectory);
    step7Expect(matchesSample(stripes, Pattern::Stripes), "load horizontal bands from build-relative assets");
    step7Expect(matchesSample(checker, Pattern::Checker), "load checker cells from build-relative assets");
    step7Expect(stripes && checker && stripes == patternImage(Pattern::Stripes) &&
                checker == patternImage(Pattern::Checker), "reuse decoded image data");

    const std::array<double, 3> vertex{0.25, 0.5, -0.75};
    const auto top = textureCoordinates(vertex, {0, 1, 0}, 1);
    const auto side = textureCoordinates(vertex, {-1, 0, 0}, 1);
    const auto sloped = textureCoordinates(vertex, {0.2, 0.4, 0.8}, 1);
    step7Expect(top == std::array<double, 2>{0.25, -0.75}, "horizontal face uses local X and Z");
    step7Expect(side == std::array<double, 2>{-0.75, 0.5}, "X-facing side uses local Z and height");
    step7Expect(sloped == std::array<double, 2>{0.25, 0.5}, "sloped wedge face keeps largest planar projection");
    step7Expect(sloped == textureCoordinates(vertex, {-0.2, -0.4, -0.8}, 1),
                "triangle winding leaves the texture basis unchanged");
    const auto denser = textureCoordinates(vertex, {0.2, 0.4, 0.8}, 2);
    step7Expect(denser[0] == 2 * sloped[0] && denser[1] == 2 * sloped[1],
                "doubling density doubles both local texture coordinates");
    if (stripes && checker) testTextureContexts(*stripes, *checker);
}
