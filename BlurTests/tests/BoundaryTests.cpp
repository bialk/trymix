#include "BlurTests/BoxBlur.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

void boxBlurH_4(float*, float*, size_t, size_t, size_t);
void boxBlurT_4(float*, float*, size_t, size_t, size_t);
namespace gpu_host {
using float3 = glm::vec3;
using std::min;
size_t workItem;
size_t get_global_id(int) { return workItem; }
#include "kernels-host.h"
}

void require(bool condition, const char* message) {
  if(!condition) throw std::runtime_error(message);
}
std::vector<float> reference(const std::vector<float>& image,
                             size_t w, size_t h, int r, bool vertical) {
  std::vector<float> result(image.size());
  for(size_t y = 0; y < h; ++y)
    for(size_t x = 0; x < w; ++x)
      for(size_t c = 0; c < 3; ++c) {
        double sum = 0;
        for(int k = -r; k <= r; ++k) {
          const size_t xx = std::clamp(int(x) + (vertical ? 0 : k), 0, int(w) - 1);
          const size_t yy = std::clamp(int(y) + (vertical ? k : 0), 0, int(h) - 1);
          sum += image[(yy * w + xx) * 3 + c];
        }
        result[(y * w + x) * 3 + c] = float(sum / (2 * r + 1));
      }
  return result;
}
void compare(const std::vector<float>& actual, const std::vector<float>& expected) {
  require(actual.size() == expected.size(), "Output size mismatch");
  for(size_t i = 0; i < actual.size(); ++i)
    require(std::abs(actual[i] - expected[i]) < 0.0002f, "Blur differs from reference");
}
int main() {
  size_t cases = 0;
  for(size_t h = 1; h <= 9; ++h)
    for(size_t w = 1; w <= 9; ++w)
      for(int r = 0; r <= 20; ++r) {
        if(size_t(2 * r + 1) > w || size_t(2 * r + 1) > h) {
          bool rejected = false;
          try { boxesForGauss(float(r), 3, w, h); }
          catch(const std::invalid_argument&) { rejected = true; }
          require(rejected, "Oversized blur window accepted");
          continue;
        }
        std::vector<float> input(w * h * 3), horizontal(input.size()), vertical(input.size());
        for(size_t i = 0; i < input.size(); ++i) input[i] = float(int(i * 17 % 31) - 15) / 7;
        for(size_t row = 0; row < h; ++row) {
          gpu_host::workItem = row;
          gpu_host::boxBlurH_4(input.data(), horizontal.data(), int(w), int(h), r);
        }
        for(size_t column = 0; column < w; ++column) {
          gpu_host::workItem = column;
          gpu_host::boxBlurT_4(input.data(), vertical.data(), int(w), int(h), r);
        }
        compare(horizontal, reference(input, w, h, r, false));
        compare(vertical, reference(input, w, h, r, true));
        if((w == 1 || w == 3 || w == 5 || w == 9) && (h == 1 || h == 3 || h == 5 || h == 9) && (r == 0 || r == 1 || r == 2 || r == 4)) {
          boxBlurH_4(input.data(), horizontal.data(), w, h, r);
          boxBlurT_4(input.data(), vertical.data(), w, h, r);
          compare(horizontal, reference(input, w, h, r, false));
          compare(vertical, reference(input, w, h, r, true));
          std::vector<float> scratch(input.size());
          auto actual = input;
          auto expected = input;
          for(size_t width : boxesForGauss(float(r), 3, w, h)) {
            expected = reference(expected, w, h, int((width - 1) / 2), false);
            expected = reference(expected, w, h, int((width - 1) / 2), true);
          }
          gaussBlur_4_cpu(actual.data(), scratch.data(), w, h, r);
          compare(actual, expected);
        }
        ++cases;
      }
  require(boxesForGauss(0, 3, 1, 1) == std::vector<size_t>({1, 1, 1}), "Zero sigma widths");
  require(boxesForGauss(1, 3, 3, 3) == std::vector<size_t>({1, 1, 3}), "Sigma one widths");
  require(boxesForGauss(10, 3, 21, 21) == std::vector<size_t>({19, 19, 21}), "Sigma ten widths");
  gaussBlur_4_cpu(nullptr, nullptr, 0, 9, 10);
  gaussBlur_4_cpu(nullptr, nullptr, 9, 0, 10);
  float pixel[3] = {1, 2, 3}, scratch[3];
  bool rejected = false;
  try { gaussBlur_4_cpu(nullptr, scratch, 1, 1, 1); }
  catch(const std::invalid_argument&) { rejected = true; }
  require(rejected, "Null input accepted");
  rejected = false;
  try { gaussBlur_4_cpu(pixel, scratch, std::numeric_limits<size_t>::max(), 2, 1); }
  catch(const std::length_error&) { rejected = true; }
  require(rejected, "Overflow dimensions accepted");
  rejected = false;
  try { boxesForGauss(std::numeric_limits<float>::infinity(), 3, 3, 3); }
  catch(const std::invalid_argument&) { rejected = true; }
  require(rejected, "Infinite sigma accepted");
  // Validate every pass before changing the image: sigma one produces {1,1,3}.
  rejected = false;
  try { gaussBlur_4_cpu(pixel, scratch, 1, 1, 1); }
  catch(const std::invalid_argument&) { rejected = true; }
  require(rejected, "Later oversized pass accepted");
  require(pixel[0] == 1 && pixel[1] == 2 && pixel[2] == 3, "Rejected blur changed input");
  require(boxesForGauss(1, 3, 3, 3) == std::vector<size_t>({1, 1, 3}), "Exact-fit window rejected");
  require(boxesForGauss(0, 3, 1, 1) == std::vector<size_t>({1, 1, 1}), "Single-pixel zero radius rejected");
  std::cout << cases << " kernel boundary cases and CPU/reference checks passed\n";
}
