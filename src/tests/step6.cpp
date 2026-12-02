#include "step6_check.h"

#include <exception>
#include <iostream>

void testStep6Model();
void testStep6Obj();
void testStep6Scene();

namespace {
int checks = 0;
int failures = 0;
}

void step6Expect(bool passed, const char* description) {
    ++checks;
    if (!passed) {
        ++failures;
        std::cerr << "FAIL " << description << '\n';
    }
}

int main() {
    try {
        testStep6Model();
        testStep6Obj();
        testStep6Scene();
    } catch (const std::exception& error) {
        std::cerr << "Step 6: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Step 6: " << checks - failures << '/' << checks << " checks passed\n";
    return failures == 0 ? 0 : 1;
}
