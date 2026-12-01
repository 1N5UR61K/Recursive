// Visual identity: charcoal / concrete, aged brass and phosphor green, with
// occult-geometry line work. Shared by the editor, the visuals and the sampler.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace theme {

inline const juce::Colour bg { 0xff111312 };       // near-black, slightly green
inline const juce::Colour panel { 0xff191c1b };    // charcoal
inline const juce::Colour panel2 { 0xff232826 };   // slate
inline const juce::Colour line { 0xff39413d };     // engraved lines
inline const juce::Colour text { 0xffdcd8cc };     // bone
inline const juce::Colour dim { 0xff8b9089 };
inline const juce::Colour brass { 0xffc9ae7c };
inline const juce::Colour brassDark { 0xff6f5e40 };
inline const juce::Colour phosphor { 0xff9cf5b8 };
inline const juce::Colour phosphorDim { 0xff3f6e52 };
inline const juce::Colour warn { 0xffd9654f };
inline const juce::Colour screen { 0xff0a0d0b };   // CRT background
inline const juce::Colour grid { 0xff1b2620 };     // CRT grid
inline const juce::Colour caption { 0xff5fa57b };  // visualiser captions
// NOTE: never copy these into other file-level constants (copy them by
// reference, or read them inside functions): start-up order is not fixed,
// and a copy can come out empty (that made text invisible in v0.6).

// Module accents (by module id), plus the sampler (id 5).
inline juce::Colour accent(int moduleId) {
  static const juce::Colour c[] = {
    juce::Colour(0xffd39a5a),  // Erosion (drive): amber brass
    juce::Colour(0xffcf7a4e),  // Magma (filter): ember copper
    juce::Colour(0xff8fe6ae),  // Morphic: phosphor
    juce::Colour(0xff98cfc2),  // Plangent: verdigris
    juce::Colour(0xffe8a33d),  // Sediment: its original orange
    juce::Colour(0xffa8ffc8),  // Sampler: bright phosphor
  };
  return (moduleId >= 0 && moduleId < 6) ? c[moduleId] : text;
}

// A stroke with a soft glow around it (phosphor / neon look).
inline void glowStroke(juce::Graphics& g, const juce::Path& p, juce::Colour c, float width) {
  g.setColour(c.withAlpha(0.10f));
  g.strokePath(p, juce::PathStrokeType(width * 4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
  g.setColour(c.withAlpha(0.25f));
  g.strokePath(p, juce::PathStrokeType(width * 2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
  g.setColour(c);
  g.strokePath(p, juce::PathStrokeType(width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// The Recursive sigil: a circle holding a hexagram holding a circle holding a
// triangle... drawn `depth` times (it is recursive, after all).
inline void sigil(juce::Graphics& g, juce::Point<float> c, float r, juce::Colour col, float width, int depth = 3) {
  juce::Path p;
  float rad = r;
  for (int d = 0; d < depth; ++d) {
    p.addEllipse(c.x - rad, c.y - rad, rad * 2, rad * 2);
    for (int t = 0; t < 2; ++t) {
      juce::Path tri;
      for (int k = 0; k < 3; ++k) {
        const float a = juce::MathConstants<float>::pi * (2.0f * k / 3.0f + (t ? 1.0f / 3.0f : 0.0f)) -
                        juce::MathConstants<float>::halfPi;
        auto pt = c + juce::Point<float>(std::cos(a), std::sin(a)) * rad;
        if (k == 0) tri.startNewSubPath(pt); else tri.lineTo(pt);
      }
      tri.closeSubPath();
      p.addPath(tri);
      if (d == depth - 1) break;  // innermost level: a single triangle
    }
    rad *= 0.5f;  // inscribed circle of the hexagram
  }
  p.addEllipse(c.x - 1.2f, c.y - 1.2f, 2.4f, 2.4f);
  glowStroke(g, p, col, width);
}

// Concrete-like texture with faint brass geometry, rendered once per size.
inline juce::Image backdrop(int w, int h) {
  juce::Image img(juce::Image::RGB, w, h, true);
  juce::Random rng(7);
  {
  juce::Graphics g(img);
  g.fillAll(bg);
  // Large soft stains.
  for (int i = 0; i < 40; ++i) {
    const float rw = 60.0f + rng.nextFloat() * 260.0f, rh = rw * (0.5f + rng.nextFloat());
    const float x = rng.nextFloat() * w - rw * 0.5f, y = rng.nextFloat() * h - rh * 0.5f;
    g.setColour((rng.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha(0.012f + rng.nextFloat() * 0.018f));
    g.fillEllipse(x, y, rw, rh);
  }
  }
  // Grain.
  juce::Image::BitmapData px(img, juce::Image::BitmapData::readWrite);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      auto c = px.getPixelColour(x, y);
      const int n = int(rng.nextInt(9)) - 4;
      auto ch = [n](juce::uint8 v) { return juce::uint8(juce::jlimit(0, 255, int(v) + n)); };
      px.setPixelColour(x, y, juce::Colour(ch(c.getRed()), ch(c.getGreen()), ch(c.getBlue())));
    }
  return img;
}

}  // namespace theme
