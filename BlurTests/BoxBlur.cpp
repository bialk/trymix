#include "BoxBlur.h"

#include <vector>
#include <cmath>
#include <thread>
#include <atomic>
#include <sstream>
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <glm/glm.hpp>
#include "apputil/parallelWithBarrier.h"

//##################################################################################################
/*!
 * \param sigma standard deviation
 * \param n number of boxes
 * \return
 */


std::vector<size_t> boxesForGauss(float sigma, size_t n, size_t w, size_t h)
{
  if(n == 0 || !std::isfinite(sigma) || sigma < 0 ||
     double(sigma) > (std::numeric_limits<int>::max() - 3) / 2)
    throw std::invalid_argument("Invalid Gaussian blur radius or pass count");

  // Ideal averaging filter width
  const double variance = double(sigma) * sigma;
  double wIdeal = std::sqrt((12.0 * variance / double(n)) + 1.0);

  size_t wl = size_t(std::floor(wIdeal));
  if(wl % 2 == 0)
    wl--;

  size_t wu = wl + 2;

  const double lowerWidth = double(wl);
  const double mIdeal = (12 * variance - double(n) * lowerWidth * lowerWidth -
                        4 * double(n) * lowerWidth - 3 * double(n)) /
                       (-4 * lowerWidth - 4);
  const size_t m = size_t(std::clamp(std::round(mIdeal), 0.0, double(n)));

  std::vector<size_t> sizes(n);
  for (size_t i=0; i<n; i++)
    sizes[i] = i < m ? wl : wu;

  // Check that every blur window fits both image dimensions before processing.
  for(const size_t width : sizes)
    if(width > w || width > h)
      throw std::invalid_argument("Blur window must fit both image dimensions");
  return sizes;
}

using float3 = glm::vec3;

inline float3 getf3(float* v, size_t index = 0)
{
  index *= 3;
  return { v[index], v[index+1], v[index+2] };
}

inline void setf3(float* dst, float3 const& v, size_t index = 0)
{
  index *= 3;
  dst[index+0] = v.x;
  dst[index+1] = v.y;
  dst[index+2] = v.z;
}

//##################################################################################################
namespace {
// The caller validates 2*r + 1 <= length once before processing the image.
void boxBlurLine(float* src, float* dst, size_t length, size_t stride, size_t r)
{
  const float scale = 1.0f / float(2 * r + 1);
  const float3 first = getf3(src);
  const float3 last = getf3(src, (length - 1) * stride);
  float3 sum = float(r + 1) * first;
  size_t sourceIndex = 0;
  for(size_t j = 0; j < r; ++j, sourceIndex += stride)
    sum += getf3(src, sourceIndex);
  size_t incoming = r * stride;
  size_t outgoing = 0;
  size_t target = 0;
  for(size_t x = 0; x <= r; ++x, incoming += stride, target += stride) {
    sum += getf3(src, incoming) - first;
    setf3(dst, sum * scale, target);
  }
  for(size_t x = r + 1; x < length - r; ++x, incoming += stride, outgoing += stride, target += stride) {
    sum += getf3(src, incoming) - getf3(src, outgoing);
    setf3(dst, sum * scale, target);
  }
  for(size_t x = length - r; x < length; ++x, outgoing += stride, target += stride) {
    sum += last - getf3(src, outgoing);
    setf3(dst, sum * scale, target);
  }
}
} // namespace

void boxBlurH_4(float* scl, float* tcl, size_t w, size_t h, size_t r)
{
  std::atomic<size_t> nextRow{0};
  parallel([&](auto) {
    for(size_t row = nextRow++; row < h; row = nextRow++)
      boxBlurLine(scl + row * w * 3, tcl + row * w * 3, w, 1, r);
  });
}

void boxBlurT_4(float* scl, float* tcl, size_t w, size_t h, size_t r)
{
  std::atomic<size_t> nextColumn{0};
  parallel([&](auto) {
    for(size_t column = nextColumn++; column < w; column = nextColumn++)
      boxBlurLine(scl + column * 3, tcl + column * 3, h, w, r);
  });
}

//##################################################################################################
void boxBlur_4(float* scl, float* tcl, size_t w, size_t h, size_t r)
{
//  std::memcpy(tcl, scl, sizeof(float3)*w*h);
//  boxBlurH_4(tcl, scl, w, h, r);
//  boxBlurT_4(scl, tcl, w, h, r);
  boxBlurH_4(scl, tcl, w, h, r);
  boxBlurT_4(tcl, scl, w, h, r);
}

////##################################################################################################
void gaussBlur_4_cpu(float* scl, float* tcl, size_t w, size_t h, size_t r)
{
  if(w == 0 || h == 0)
    return;
  if(!scl || !tcl || scl == tcl)
    throw std::invalid_argument("Blur requires separate, non-null image buffers");
  if(w > std::numeric_limits<size_t>::max() / (3 * sizeof(float)) / h)
    throw std::length_error("Blur image dimensions are too large");
  std::vector<size_t> bxs = boxesForGauss(float(r), 3, w, h);
//  boxBlur_4(scl, tcl, w, h, (bxs[0] - 1) / 2);
//  boxBlur_4(tcl, scl, w, h, (bxs[1] - 1) / 2);
//  boxBlur_4(scl, tcl, w, h, (bxs[2] - 1) / 2);
  boxBlur_4(scl, tcl, w, h, (bxs[0] - 1) / 2);
  boxBlur_4(scl, tcl, w, h, (bxs[1] - 1) / 2);
  boxBlur_4(scl, tcl, w, h, (bxs[2] - 1) / 2);
//  std::memcpy(tcl, scl, sizeof(float3)*w*h);
}











#ifdef off_
//##################################################################################################
/*!
 * \param sigma standard deviation
 * \param n number of boxes
 * \return
 */
//##################################################################################################
void boxBlurH_4(float* scl_, float* tcl_, size_t w, size_t h, size_t r)
{
  float3* scl = reinterpret_cast<float3*>(scl_);
  float3* tcl = reinterpret_cast<float3*>(tcl_);
  const size_t nHead = r+1;
  const size_t nTail = r;
  const size_t nBody = w-(nHead+nTail);

  const float iarr = 1.0f / float(r + r + 1);

  std::atomic<std::size_t> c{0};
  parallel([&](auto /*locker*/)
  {
    for(;;)
    {
      size_t const i = c++;

      if(i>=h)
        return;

      {
        size_t ti = i * w;
        size_t li = ti;
        size_t ri = ti + r;

        float3* liSCL = &scl[li];
        float3* riSCL = &scl[ri];
        float3* tiTCL = &tcl[ti];

        float3 fv = scl[ti];
        float3 lv = scl[ti + w - 1];
        float3 val = float(r + 1)*fv;

        for(size_t j=0; j<r; j++)
          val += scl[ti+j];

        for(float3* tiTCLMax=tiTCL+nHead; tiTCL<tiTCLMax; riSCL++, tiTCL++)
        {
          val += *riSCL - fv;
          (*tiTCL) = val*iarr;
        }

        for(float3* tiTCLMax=tiTCL+nBody; tiTCL<tiTCLMax; liSCL++, riSCL++, tiTCL++)
        {
          val += *riSCL - *liSCL;
          (*tiTCL) = val*iarr;
        }

        for(float3* tiTCLMax=tiTCL+nTail; tiTCL<tiTCLMax; liSCL++, tiTCL++)
        {
          val += lv - *liSCL;
          (*tiTCL) = val*iarr;
        }
      }
    }
  });
}

//##################################################################################################
void boxBlurT_4(float* scl_, float* tcl_, size_t w, size_t h, size_t r)
{
  float3* scl = reinterpret_cast<float3*>(scl_);
  float3* tcl = reinterpret_cast<float3*>(tcl_);

  float iarr = 1.0f / float(r + r + 1);

  std::atomic<size_t> c{0};
  parallel([&](auto /*locker*/)
  {
    for(;;)
    {
      size_t const i = c++;

      if(i>=w)
        return;

      size_t ti = i;
      size_t li = ti;
      size_t ri = ti + r * w;

      float3 fv = scl[ti];
      float3 lv = scl[ti + w * (h - 1)];
      float3 val = float(r + 1)*fv;

      for(size_t j=0; j<r; j++)
        val += scl[ti + j * w];

      for(size_t j=0; j<=r; j++)
      {
        val += scl[ri] - fv;
        tcl[ti] = val*iarr;
        ri += w; ti += w;
      }

      for(size_t j=r+1; j<h-r; j++)
      {
        val += scl[ri] - scl[li];
        tcl[ti] = val*iarr;
        li += w;
        ri += w;
        ti += w;
      }

      for(size_t j=h-r; j<h; j++)
      {
        val += lv-scl[li];
        tcl[ti] = val*iarr;
        li += w;
        ti += w;
      }
    }
  });
}

//##################################################################################################
void boxBlur_4(float* scl, float* tcl, size_t w, size_t h, size_t r)
{
  std::memcpy(tcl, scl, sizeof(float3)*w*h);
  boxBlurH_4(tcl, scl, w, h, r);
  boxBlurT_4(scl, tcl, w, h, r);
}

//##################################################################################################
void gaussBlur_4(float* scl, float* tcl, size_t w, size_t h, size_t r)
{
  std::vector<size_t> bxs = boxesForGauss(float(r), 3, w, h);
  boxBlur_4(scl, tcl, w, h, (bxs[0] - 1) / 2);
  boxBlur_4(tcl, scl, w, h, (bxs[1] - 1) / 2);
  boxBlur_4(scl, tcl, w, h, (bxs[2] - 1) / 2);
}
#endif
