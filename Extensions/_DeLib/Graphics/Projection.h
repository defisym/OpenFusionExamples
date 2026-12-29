#pragma once

#include "PixelBuffer.h"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace ofe::graphics {
struct Projection {
    Texture::Size size{};
    int left{}, top{}, hotX{}, hotY{};
    double inverse[3][3]{};
};

// Parse on the calling side so no STL string crosses the plugin ABI.
inline bool PrepareProjection(Texture::Size source, const std::wstring& matrix,
                              int hx, int hy, Projection& out) {
    // Parse Fusion's {{a,b,c},{d,e,f},{g,h,i}} in the invariant locale.
    auto text = matrix;
    for (auto& c : text) if (c == L'{' || c == L'}' || c == L',') c = L' ';
    std::wistringstream input(text);
    input.imbue(std::locale::classic());
    double m[9];
    for (double& value : m) if (!(input >> value) || !std::isfinite(value)) return false;
    if (!(input >> std::ws).eof()) return false;
    const auto [a,b,c,d,e,f,g,h,i] = m;
    if (a == 1 && e == 1 && i == 1 && !b && !c && !d && !f && !g && !h) return false;
    // Homogeneous division cancels the inverse determinant.
    const double inverse[3][3] = {{e*i-f*h,c*h-b*i,b*f-c*e},
                                  {f*g-d*i,a*i-c*g,c*d-a*f},
                                  {d*h-e*g,b*g-a*h,a*e-b*d}};
    double det = a*inverse[0][0]+b*inverse[1][0]+c*inverse[2][0];
    if (!std::isfinite(det) || det == 0 || !i) return false;
    auto project = [](const double* mat, double x, double y) {
        double z = mat[6]*x+mat[7]*y+mat[8];
        return std::pair{(mat[0]*x+mat[1]*y+mat[2])/z,(mat[3]*x+mat[4]*y+mat[5])/z};
    };
    auto valid = [](double v) { return std::isfinite(v) && std::abs(v) <= INT32_MAX; };
    auto [w,height] = source;
    double left = c/i, top = f/i, right = left, bottom = top;
    for (int y : {0,height}) for (int x : {0,w}) {
        if (!std::isfinite(g*x+h*y+i) || (g*x+h*y+i)/i <= 0) return false; // Horizon crosses the image.
        auto [u,v] = project(m,x,y);
        if (!valid(u) || !valid(v)) return false;
        left = (std::min)(left,u); right = (std::max)(right,u);
        top = (std::min)(top,v); bottom = (std::max)(bottom,v);
    }
    auto [hotX,hotY] = project(m,hx,hy);
    if (!valid(hotX) || !valid(hotY) || right-left > 32768 || bottom-top > 32768) return false;
    Texture::Size size{int(right-left),int(bottom-top)};
    if (!PixelBuffer::Valid(size)) return false;
    out = {size,int(left),int(top),int(hotX),int(hotY)};
    for (int row=0; row<3; ++row) for (int col=0; col<3; ++col) {
        if (!std::isfinite(inverse[row][col])) return false;
        out.inverse[row][col] = inverse[row][col];
    }
    return true;
}
} // namespace ofe::graphics
