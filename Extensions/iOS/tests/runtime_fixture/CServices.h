#pragma once
inline int swapRGB(int rgb) {return ((rgb & 255)<<16) | (rgb & 65280) | ((rgb >> 16)&255);}
inline int SemiTranspToAlpha(int value) {return value == 128 ? 0 : 255 - 2*value;}
