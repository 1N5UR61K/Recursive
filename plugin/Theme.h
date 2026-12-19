// Visual identity: charcoal / concrete, aged brass and phosphor green, with
// occult-geometry line work. Shared by the editor, the visuals and the sampler.
#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "RecursiveAssets.h"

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
inline const juce::Colour sliceLine { 0xfff2ecd8 }; // slice edges: bright ivory (grid lines stay dim green/brass)
// NOTE: never copy these into other file-level constants (copy them by
// reference, or read them inside functions): start-up order is not fixed,
// and a copy can come out empty (that made text invisible in v0.6).

// Module accents (by module id), plus the sampler (id 5).
inline juce::Colour accent(int moduleId) {
  // Saturated and spread around the colour wheel so no two modules look alike.
  static const juce::Colour c[] = {
    juce::Colour(0xffff4a32),  // Erosion (drive): lava red (swapped with Magma in v0.8)
    juce::Colour(0xffff7326),  // Magma (filter): orange-red, between Erosion's red and Sediment's orange (v1.5)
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

// The logo mark (the owner's spray-painted sigil, plugin/resources/logo_mask.png): a white
// shape on transparent, drawn in any colour. `c` = centre, `s` = height. `width` > 0 adds a
// soft glow around it (the header); 0 = flat (the faint graffiti in the backdrop).
inline void logoMark(juce::Graphics& g, juce::Point<float> c, float s, juce::Colour col, float width) {
  static const juce::Image img = juce::ImageCache::getFromMemory(RecursiveAssets::logo_mask_png, RecursiveAssets::logo_mask_pngSize);
  if (!img.isValid()) return;
  const float w = s * float(img.getWidth()) / float(img.getHeight());
  const auto area = juce::Rectangle<float>(w, s).withCentre(c);
  auto draw = [&](juce::Rectangle<float> r, float alpha) {
    g.setColour(col.withMultipliedAlpha(alpha));
    g.drawImage(img, r, juce::RectanglePlacement::stretchToFit, true);
  };
  if (width > 0.0f) {  // glow: a few slightly larger, fainter copies
    for (float grow : { 3.0f, 1.8f }) draw(area.expanded(grow * width * 0.6f), grow > 2.0f ? 0.10f : 0.22f);
  }
  draw(area, 1.0f);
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

// Concrete-like texture with ink drips, spray and faint graffiti sigils, rendered once per size.
inline juce::Image backdrop(int w, int h) {
  juce::Image img(juce::Image::RGB, w, h, true);
  juce::Random rng(7);
  {
    juce::Graphics g(img);
    g.fillAll(bg);
    // Large soft stains.
    for (int i = 0; i < 48; ++i) {
      const float rw = 60.0f + rng.nextFloat() * 260.0f, rh = rw * (0.5f + rng.nextFloat());
      const float x = rng.nextFloat() * w - rw * 0.5f, y = rng.nextFloat() * h - rh * 0.5f;
      g.setColour((rng.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha(0.018f + rng.nextFloat() * 0.03f));
      g.fillEllipse(x, y, rw, rh);
    }
    // Concrete pores: tiny dark pits and pale flecks.
    for (int i = 0; i < w * h / 700; ++i) {
      const float s = 0.6f + rng.nextFloat() * 1.8f;
      const bool pit = rng.nextFloat() < 0.7f;
      g.setColour(pit ? juce::Colours::black.withAlpha(0.35f) : text.withAlpha(0.06f));
      g.fillEllipse(rng.nextFloat() * w, rng.nextFloat() * h, s, s * (0.6f + rng.nextFloat() * 0.8f));
    }
  }
  // Graffiti layer: drawn at full strength, then laid over the concrete very faintly.
  {
    juce::Image ink(juce::Image::ARGB, w, h, true);
    {
      juce::Graphics g(ink);
      const juce::Colour inks[] = { brass, phosphor, accent(0), accent(1), accent(2), accent(3), accent(4), text };
      auto pick = [&] { return inks[rng.nextInt(8)]; };
      // Ink drips: a blot, and paint running down from it.
      for (int i = 0; i < 18; ++i) {
        const float x = rng.nextFloat() * w, y = rng.nextFloat() * h * 0.9f;
        const float br = 3.0f + rng.nextFloat() * 9.0f;
        const auto col = pick().withAlpha(0.55f);
        g.setColour(col);
        g.fillEllipse(x - br, y - br * 0.6f, br * 2.0f, br * 1.3f);
        const int runs = 1 + rng.nextInt(3);
        for (int k = 0; k < runs; ++k) {
          const float dx = (rng.nextFloat() - 0.5f) * br * 1.4f, len = 12.0f + rng.nextFloat() * 90.0f;
          const float wd = 0.8f + rng.nextFloat() * 1.8f;
          juce::Path run;
          run.startNewSubPath(x + dx, y);
          run.quadraticTo(x + dx + (rng.nextFloat() - 0.5f) * 3.0f, y + len * 0.5f, x + dx, y + len);
          g.strokePath(run, juce::PathStrokeType(wd, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
          g.fillEllipse(x + dx - wd * 1.1f, y + len - wd * 0.6f, wd * 2.2f, wd * 2.8f);  // the drop at the end
        }
      }
      // Spray-paint clouds.
      for (int i = 0; i < 9; ++i) {
        const float cx = rng.nextFloat() * w, cy = rng.nextFloat() * h, rad = 14.0f + rng.nextFloat() * 40.0f;
        const auto col = pick();
        for (int d = 0; d < 260; ++d) {
          const float a = rng.nextFloat() * juce::MathConstants<float>::twoPi;
          const float dist = rad * std::sqrt(-2.0f * std::log(std::max(1e-4f, rng.nextFloat()))) * 0.45f;
          const float s = 0.6f + rng.nextFloat() * 1.3f;
          g.setColour(col.withAlpha(0.25f + rng.nextFloat() * 0.4f));
          g.fillEllipse(cx + std::cos(a) * dist, cy + std::sin(a) * dist, s, s);
        }
      }
      // Sigils and glyphs, tagged at odd angles.
      for (int i = 0; i < 16; ++i) {
        const juce::Point<float> c(rng.nextFloat() * w, rng.nextFloat() * h);
        const float r = 9.0f + rng.nextFloat() * 26.0f;
        juce::Graphics::ScopedSaveState st(g);
        g.addTransform(juce::AffineTransform::rotation((rng.nextFloat() - 0.5f) * 1.2f, c.x, c.y));
        const int kind = rng.nextInt(8);
        const auto col = pick();
        if (kind < 6) moduleGlyph(g, kind, c, r, col, 1.4f);
        else if (kind == 6) logoMark(g, c, r * 2.2f, col, 0.0f);
        else sigil(g, c, r, col, 1.2f, 2);
      }
      // Scribbled tags: quick looping strokes.
      for (int i = 0; i < 7; ++i) {
        float x = rng.nextFloat() * w, y = rng.nextFloat() * h;
        juce::Path tag;
        tag.startNewSubPath(x, y);
        const int n = 5 + rng.nextInt(6);
        for (int k = 0; k < n; ++k) {
          const float nx = x + 6.0f + rng.nextFloat() * 18.0f, ny = y + (rng.nextFloat() - 0.5f) * 26.0f;
          tag.quadraticTo(x + (rng.nextFloat() - 0.3f) * 20.0f, y + (rng.nextFloat() - 0.5f) * 34.0f, nx, ny);
          x = nx; y = ny;
        }
        g.setColour(pick().withAlpha(0.8f));
        g.strokePath(tag, juce::PathStrokeType(1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
      }
    }
    juce::Graphics g(img);
    g.setOpacity(0.13f);
    g.drawImageAt(ink, 0, 0);
  }
  // Grain.
  juce::Image::BitmapData px(img, juce::Image::BitmapData::readWrite);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      auto c = px.getPixelColour(x, y);
      const int n = int(rng.nextInt(13)) - 6;
      auto ch = [n](juce::uint8 v) { return juce::uint8(juce::jlimit(0, 255, int(v) + n)); };
      px.setPixelColour(x, y, juce::Colour(ch(c.getRed()), ch(c.getGreen()), ch(c.getBlue())));
    }
  return img;
}

}  // namespace theme
