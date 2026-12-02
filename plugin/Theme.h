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
  // Saturated and spread around the colour wheel so no two modules look alike.
  static const juce::Colour c[] = {
    juce::Colour(0xffff4f9a),  // Erosion (drive): acid magenta
    juce::Colour(0xffff4a32),  // Magma (filter): lava red
    juce::Colour(0xffa771ff),  // Morphic: violet
    juce::Colour(0xff2fd8ea),  // Plangent: resonant cyan
    juce::Colour(0xfff0a030),  // Sediment: its original orange
    juce::Colour(0xff5cff8f),  // Sampler: phosphor green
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

// The logo mark: a stem falling into a downward triangle, with a hooked second
// stroke on the left (after the owner's mood board). `s` = overall height.
inline void logoMark(juce::Graphics& g, juce::Point<float> c, float s, juce::Colour col, float width) {
  juce::Path p;
  const float h = s * 0.5f;
  // Triangle, apex down.
  p.startNewSubPath(c.x - h * 0.78f, c.y + h * 0.08f);
  p.lineTo(c.x + h * 0.78f, c.y + h * 0.08f);
  p.lineTo(c.x, c.y + h);
  p.closeSubPath();
  // Main stem, from the top into the apex.
  p.startNewSubPath(c.x, c.y - h);
  p.lineTo(c.x, c.y + h * 0.82f);
  // Hook: down on the left, then back up into the stem.
  p.startNewSubPath(c.x - h * 0.38f, c.y - h * 0.78f);
  p.lineTo(c.x - h * 0.38f, c.y - h * 0.12f);
  p.lineTo(c.x, c.y - h * 0.4f);
  glowStroke(g, p, col, width);
}

// One sigil per module (by module id; 5 = the sampler), drawn in a circle of radius r.
inline void moduleGlyph(juce::Graphics& g, int moduleId, juce::Point<float> c, float r, juce::Colour col, float width) {
  juce::Path p;
  auto tri = [&p, c](float rad, bool down, float rot = 0.0f) {
    for (int k = 0; k < 3; ++k) {
      const float a = juce::MathConstants<float>::twoPi * float(k) / 3.0f + rot +
                      (down ? juce::MathConstants<float>::halfPi : -juce::MathConstants<float>::halfPi);
      const auto pt = c + juce::Point<float>(std::cos(a), std::sin(a)) * rad;
      if (k == 0) p.startNewSubPath(pt); else p.lineTo(pt);
    }
    p.closeSubPath();
  };
  auto circle = [&p, c](float rad, float dx = 0.0f, float dy = 0.0f) {
    p.addEllipse(c.x + dx - rad, c.y + dy - rad, rad * 2.0f, rad * 2.0f);
  };
  auto line = [&p, c](float x0, float y0, float x1, float y1) {
    p.startNewSubPath(c.x + x0, c.y + y0);
    p.lineTo(c.x + x1, c.y + y1);
  };
  switch (moduleId) {
    case 0:  // Erosion: the earth triangle (down, barred), worn by a crack
      circle(r);
      tri(r * 0.8f, true);
      line(-r * 0.4f, -r * 0.1f, r * 0.4f, -r * 0.1f);
      line(-r * 0.12f, r * 0.12f, r * 0.06f, r * 0.26f);
      p.lineTo(c.x - r * 0.04f, c.y + r * 0.44f);
      break;
    case 1:  // Magma: fire triangles, one inside the other, with a core
      circle(r);
      tri(r * 0.82f, false);
      tri(r * 0.36f, false);
      circle(r * 0.07f, 0.0f, r * 0.05f);
      break;
    case 2:  // Morphic: vesica piscis (two worlds overlapping) and the axis between them
      circle(r * 0.6f, -r * 0.34f, 0.0f);
      circle(r * 0.6f, r * 0.34f, 0.0f);
      line(0.0f, -r, 0.0f, r);
      circle(r * 0.06f, 0.0f, -r);
      circle(r * 0.06f, 0.0f, r);
      break;
    case 3:  // Plangent: rings of resonance and a struck point
      circle(r);
      circle(r * 0.64f);
      circle(r * 0.3f);
      circle(r * 0.06f);
      line(-r * 1.0f, 0.0f, -r * 0.7f, 0.0f);
      line(r * 0.7f, 0.0f, r * 1.0f, 0.0f);
      break;
    case 4: {  // Sediment: a diamond holding strata that thin towards the bottom
      p.startNewSubPath(c.x, c.y - r);
      p.lineTo(c.x + r, c.y);
      p.lineTo(c.x, c.y + r);
      p.lineTo(c.x - r, c.y);
      p.closeSubPath();
      for (int i = 0; i < 4; ++i) {
        const float y = -r * 0.45f + r * 0.3f * float(i);
        const float half = (r - std::abs(y)) * (0.78f - 0.12f * float(i));
        line(-half, y, half, y);
      }
      break;
    }
    default: {  // Sampler: a hexagon with a wave running through it
      for (int k = 0; k < 6; ++k) {
        const float a = juce::MathConstants<float>::twoPi * float(k) / 6.0f;
        const auto pt = c + juce::Point<float>(std::cos(a), std::sin(a)) * r;
        if (k == 0) p.startNewSubPath(pt); else p.lineTo(pt);
      }
      p.closeSubPath();
      for (int i = 0; i <= 24; ++i) {
        const float t = float(i) / 24.0f;
        const auto pt = juce::Point<float>(c.x - r * 0.72f + t * r * 1.44f,
                                           c.y - std::sin(t * juce::MathConstants<float>::twoPi) * r * 0.36f);
        if (i == 0) p.startNewSubPath(pt); else p.lineTo(pt);
      }
      break;
    }
  }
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
