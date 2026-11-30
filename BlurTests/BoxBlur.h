#pragma once

#include <vector>
#include <thread>

#include <glm/glm.hpp>

//##################################################################################################
// Reject box windows that do not fit both image dimensions, before any pass runs.
std::vector<size_t> boxesForGauss(float sigma, size_t n, size_t w, size_t h);

//##################################################################################################
void gaussBlur_4_cpu(float* scl, float* tcl, size_t w, size_t h, size_t r);
