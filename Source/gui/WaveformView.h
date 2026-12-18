#pragma once

#include "Components.h"

namespace morpheme::ui
{
    /** Min/max peak pyramid of the mono mix for fast drawing at any zoom. */
    class PeakCache
    {
    public:
        void build (const SampleData* sd)
        {
            source = sd;
            levels.clear();
            if (sd == nullptr || sd->audio.getNumSamples() == 0) return;
            const auto& a = sd->audio;
            const int n = a.getNumSamples();
            std::vector<std::pair<float, float>> base ((size_t) (n + kBase - 1) / kBase, { 0.0f, 0.0f });
            for (int b = 0; b < (int) base.size(); ++b)
            {
                float mn = 1.0f, mx = -1.0f;
                for (int i = b * kBase; i < std::min (n, (b + 1) * kBase); ++i)
                {
                    float v = 0.0f;
                    for (int c = 0; c < a.getNumChannels(); ++c) v += a.getSample (c, i);
                    v /= (float) a.getNumChannels();
                    mn = std::min (mn, v);
                    mx = std::max (mx, v);
                }
                base[(size_t) b] = { mn, mx };
            }
            levels.push_back (std::move (base));
            while (levels.back().size() > 64)
            {
                const auto& prev = levels.back();
                std::vector<std::pair<float, float>> next ((prev.size() + 7) / 8);
                for (size_t i = 0; i < next.size(); ++i)
                {
                    float mn = 1.0f, mx = -1.0f;
                    for (size_t j = i * 8; j < std::min (prev.size(), i * 8 + 8); ++j)
                    {
                        mn = std::min (mn, prev[j].first);
                        mx = std::max (mx, prev[j].second);
                    }
                    next[i] = { mn, mx };
                }
                levels.push_back (std::move (next));
            }
        }

        const SampleData* source = nullptr;

        /** min/max of the mono mix over [a, b) source frames. */
        std::pair<float, float> range (double a, double b) const
        {
            if (source == nullptr || levels.empty()) return { 0.0f, 0.0f };
            const int n = source->audio.getNumSamples();
            a = jlimit (0.0, (double) n, a);
            b = jlimit (a, (double) n, b);
            const double span = b - a;
            if (span < kBase)
            {
                // direct read for deep zoom
                float mn = 1.0f, mx = -1.0f;
                const int i0 = (int) a, i1 = jmax (i0 + 1, (int) std::ceil (b));
                for (int i = i0; i < jmin (n, i1 + 1); ++i)
                {
                    float v = 0.0f;
                    for (int c = 0; c < source->audio.getNumChannels(); ++c) v += source->audio.getSample (c, i);
                    v /= (float) source->audio.getNumChannels();
                    mn = jmin (mn, v); mx = jmax (mx, v);
                }
                return mn > mx ? std::pair<float, float> { 0.0f, 0.0f } : std::pair<float, float> { mn, mx };
            }
            int lvl = 0;
            double bucket = kBase;
            while (lvl + 1 < (int) levels.size() && span / (bucket * 8.0) >= 2.0) { ++lvl; bucket *= 8.0; }
            const auto& L = levels[(size_t) lvl];
            const int b0 = (int) (a / bucket), b1 = jmin ((int) L.size(), jmax (b0 + 1, (int) std::ceil (b / bucket)));
            float mn = 1.0f, mx = -1.0f;
            for (int i = b0; i < b1; ++i) { mn = jmin (mn, L[(size_t) i].first); mx = jmax (mx, L[(size_t) i].second); }
            return mn > mx ? std::pair<float, float> { 0.0f, 0.0f } : std::pair<float, float> { mn, mx };
        }

    private:
        static constexpr int kBase = 64;
        std::vector<std::vector<std::pair<float, float>>> levels;
    };

    //==========================================================================
    class WaveformView final : public Component, public SettableTooltipClient
    {
    public:
        explicit WaveformView (MorphemeProcessor& p) : proc (p)
        {
            setTooltip ("Click a slice to hear it. Drag a marker to move it (hold Alt to skip zero-crossing snap), "
                        "double-click to add a marker, right-click for more. Mouse wheel zooms, Shift+wheel scrolls.");
            setWantsKeyboardFocus (false);
            playheads.fill (-1.0);
        }

        void refresh()
        {
            kit = proc.getKit();
            const SampleData* sd = kit->hasSample() ? kit->sample.get() : nullptr;
            if (sd != cache.source)
            {
                cache.build (sd);
                const auto [mn, mx] = cache.range (0.0, sd != nullptr ? (double) sd->audio.getNumSamples() : 0.0);
                const float pk = jmax (std::abs (mn), std::abs (mx));
                displayGain = pk > 1.0e-4f ? jmin (8.0f, 1.0f / pk) : 1.0f;
                viewStart = 0.0;
                viewLen = sd != nullptr ? (double) sd->audio.getNumSamples() : 1.0;
            }
            repaint();
        }

        PeakCache& getCache() { return cache; }

        /** Called ~30 Hz: repaints if playheads moved. */
        void tick()
        {
            std::array<double, SamplerEngine::kMaxVoices> pos {};
            bool changed = false;
            const auto& info = proc.getVoiceInfo();
            for (int i = 0; i < SamplerEngine::kMaxVoices; ++i)
            {
                pos[(size_t) i] = info[(size_t) i].slice.load() >= 0 ? info[(size_t) i].position.load() : -1.0;
                if (pos[(size_t) i] != playheads[(size_t) i]) changed = true;
            }
            if (changed) { playheads = pos; repaint (waveArea()); }
            const bool busy = proc.isBusy();
            if (busy || busy != wasBusy) repaint();
            wasBusy = busy;
        }

        void zoomBy (double factor, double anchorFrac = 0.5)
        {
            if (! kit->hasSample()) return;
            const double total = (double) kit->sample->audio.getNumSamples();
            const double anchor = viewStart + viewLen * anchorFrac;
            viewLen = jlimit (jmin (total, kit->sample->sampleRate * 0.02), total, viewLen * factor);
            viewStart = jlimit (0.0, jmax (0.0, total - viewLen), anchor - viewLen * anchorFrac);
            repaint();
        }
        void zoomToFit() { if (kit->hasSample()) { viewStart = 0; viewLen = (double) kit->sample->audio.getNumSamples(); repaint(); } }
        void showSlice (int i)
        {
            if (! kit->hasSample() || ! isPositiveAndBelow (i, (int) kit->slices.size())) return;
            const auto& s = kit->slices[(size_t) i];
            if (s.start >= viewStart && s.end <= viewStart + viewLen) return;
            const double total = (double) kit->sample->audio.getNumSamples();
            viewStart = jlimit (0.0, jmax (0.0, total - viewLen), (double) (s.start + s.end) * 0.5 - viewLen * 0.5);
            repaint();
        }

        //----------------------------------------------------------------------
        void paint (Graphics& g) override
        {
            using namespace colours;
            auto area = waveArea().toFloat();
            g.setColour (panel);
            g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
            g.setColour (line (0.08f));
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 6.0f, 1.0f);

            if (! kit->hasSample())
            {
                paintEmpty (g, area);
                return;
            }

            const int selected = proc.getSelectedSlice();
            const auto& slices = kit->slices;
            const float midY = area.getCentreY();
            const float halfH = (area.getHeight() * 0.5f - 10.0f) * displayGain;

            // slice bands
            for (int i = 0; i < (int) slices.size(); ++i)
            {
                const auto& s = slices[(size_t) i];
                const float x0 = xFor ((double) s.start), x1 = xFor ((double) s.end);
                if (x1 < area.getX() || x0 > area.getRight()) continue;
                const auto c = forClass ((int) s.cls);
                const bool mapped = kit->padForSlice (i) >= 0;
                auto band = Rectangle<float> (x0, area.getY(), x1 - x0, area.getHeight()).getIntersection (area);
                g.setColour (c.withAlpha (i == selected ? 0.13f : (mapped ? 0.045f : 0.015f)));
                g.fillRect (band);
                // class bar at the top
                g.setColour (c.withAlpha (mapped ? (i == selected ? 1.0f : 0.7f) : 0.25f));
                g.fillRect (band.withHeight (i == selected ? 3.0f : 2.0f));
                // trims shown as hatched dim areas
                if (s.p.trimStart > 0.0f || s.p.trimEnd > 0.0f)
                {
                    const double len = (double) s.length();
                    const float ta = xFor (s.start + len * s.p.trimStart), tb = xFor (s.end - len * s.p.trimEnd);
                    g.setColour (bg.withAlpha (0.55f));
                    g.fillRect (Rectangle<float> (x0, area.getY() + 3.0f, ta - x0, area.getHeight() - 3.0f).getIntersection (area));
                    g.fillRect (Rectangle<float> (tb, area.getY() + 3.0f, x1 - tb, area.getHeight() - 3.0f).getIntersection (area));
                }
            }

            // centre line
            g.setColour (line (0.06f));
            g.drawHorizontalLine ((int) midY, area.getX(), area.getRight());

            // waveform, coloured by the slice under each column
            {
                int si = sliceAt (frameFor (area.getX()));
                for (int px = (int) area.getX(); px < (int) area.getRight(); ++px)
                {
                    const double a = frameFor ((float) px), b = frameFor ((float) px + 1.0f);
                    while (si + 1 < (int) slices.size() && slices[(size_t) si + 1].start <= a) ++si;
                    if (si < 0) si = 0;
                    const auto [mn, mx] = cache.range (a, b);
                    const auto& s = slices[(size_t) jmin (si, (int) slices.size() - 1)];
                    const bool mapped = kit->padForSlice (si) >= 0;
                    Colour c = s.cls == SliceClass::Silence ? dim : forClass ((int) s.cls);
                    if (! mapped) c = c.withMultipliedAlpha (0.4f);
                    if (si == selected) c = c.brighter (0.15f);
                    const float y0 = midY - mx * halfH, y1 = midY - mn * halfH;
                    g.setColour (c.withMultipliedAlpha (0.92f));
                    g.fillRect ((float) px, y0, 1.0f, jmax (1.0f, y1 - y0));
                }
            }

            // markers + labels
            g.setFont (Fonts::get().make (Weight::semibold, 10.0f));
            for (int i = 0; i < (int) slices.size(); ++i)
            {
                const auto& s = slices[(size_t) i];
                const float x = xFor ((double) s.start);
                const float xe = xFor ((double) s.end);
                if (xe < area.getX() || x > area.getRight()) continue;
                if (i > 0 && x >= area.getX())
                {
                    const bool hot = i == hoverMarker || i == dragMarker;
                    g.setColour (hot ? accent : line (0.28f));
                    g.fillRect (x - (hot ? 0.5f : 0.0f), area.getY(), hot ? 2.0f : 1.0f, area.getHeight());
                    Path tri;
                    tri.addTriangle (x - 4.0f, area.getY(), x + 4.0f, area.getY(), x, area.getY() + 6.0f);
                    g.setColour (hot ? accent : line (0.5f));
                    g.fillPath (tri);
                }
                if (xe - x > 24.0f)
                {
                    const int pad = kit->padForSlice (i);
                    g.setColour (i == selected ? fg : muted.withAlpha (pad >= 0 ? 0.9f : 0.45f));
                    g.drawText (String (i + 1).paddedLeft ('0', 2), Rectangle<float> (jmax (x, area.getX()) + 5.0f, area.getY() + 5.0f, 30.0f, 12.0f),
                                Justification::centredLeft, false);
                }
            }

            // playheads
            for (double p : playheads)
            {
                if (p < 0.0) continue;
                const float x = xFor (p);
                if (x < area.getX() || x > area.getRight()) continue;
                g.setColour (accent.withAlpha (0.25f));
                g.fillRect (x - 2.0f, area.getY(), 5.0f, area.getHeight());
                g.setColour (accent);
                g.fillRect (x, area.getY(), 1.5f, area.getHeight());
            }

            paintTimeTicks (g, area);
            paintOverview (g);

            if (proc.isBusy()) paintProgress (g, area);
        }

        //----------------------------------------------------------------------
        void mouseMove (const MouseEvent& e) override
        {
            const int m = markerAt (e.position.x);
            if (m != hoverMarker)
            {
                hoverMarker = m;
                setMouseCursor (m > 0 ? MouseCursor::LeftRightResizeCursor : MouseCursor::NormalCursor);
                repaint();
            }
        }
        void mouseExit (const MouseEvent&) override { if (hoverMarker >= 0) { hoverMarker = -1; repaint(); } }

        void mouseDown (const MouseEvent& e) override
        {
            if (! kit->hasSample()) { if (onLoadRequest) onLoadRequest(); return; }
            if (overviewArea().contains (e.getPosition())) { overviewDrag = true; centreOn (e.position.x); return; }
            if (e.mods.isPopupMenu()) { showMenu (e); return; }
            dragMarker = markerAt (e.position.x);
            if (dragMarker > 0) { repaint(); return; }
            dragMarker = -1;
            const int s = sliceAt (frameFor (e.position.x));
            if (s >= 0)
            {
                proc.setSelectedSlice (s);
                proc.previewSlice (s, true);
                previewing = true;
            }
        }

        void mouseDrag (const MouseEvent& e) override
        {
            if (overviewDrag) { centreOn (e.position.x); return; }
            if (dragMarker > 0)
            {
                proc.moveBoundary (dragMarker, (int64_t) frameFor (e.position.x), ! e.mods.isAltDown(), false);
                moved = true;
            }
        }

        void mouseUp (const MouseEvent&) override
        {
            if (previewing) { proc.previewSlice (proc.getSelectedSlice(), false); previewing = false; }
            if (dragMarker > 0 && moved) proc.commitHistory ("Move marker");
            dragMarker = -1;
            moved = overviewDrag = false;
            repaint();
        }

        void mouseDoubleClick (const MouseEvent& e) override
        {
            if (! kit->hasSample() || ! waveArea().contains (e.getPosition()) || markerAt (e.position.x) > 0) return;
            proc.addBoundary ((int64_t) frameFor (e.position.x));
        }

        void mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w) override
        {
            if (! kit->hasSample()) return;
            const bool scroll = e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY);
            if (scroll)
            {
                const double total = (double) kit->sample->audio.getNumSamples();
                const double d = (std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : -w.deltaY) * viewLen * 0.5;
                viewStart = jlimit (0.0, jmax (0.0, total - viewLen), viewStart + d);
                repaint();
            }
            else
            {
                const auto area = waveArea().toFloat();
                zoomBy (std::pow (1.25, -w.deltaY * 4.0), jlimit (0.0, 1.0, (double) ((e.position.x - area.getX()) / area.getWidth())));
            }
        }

        std::function<void()> onLoadRequest;

    private:
        Rectangle<int> waveArea() const { return getLocalBounds().reduced (1).withTrimmedBottom (22); }
        Rectangle<int> overviewArea() const { return getLocalBounds().removeFromBottom (20).reduced (8, 3); }

        float xFor (double frame) const
        {
            const auto a = waveArea().toFloat();
            return a.getX() + (float) ((frame - viewStart) / viewLen) * a.getWidth();
        }
        double frameFor (float x) const
        {
            const auto a = waveArea().toFloat();
            return viewStart + (double) ((x - a.getX()) / a.getWidth()) * viewLen;
        }
        int sliceAt (double frame) const
        {
            const auto& s = kit->slices;
            for (int i = 0; i < (int) s.size(); ++i)
                if (frame >= (double) s[(size_t) i].start && frame < (double) s[(size_t) i].end) return i;
            return s.empty() ? -1 : (frame < 0 ? 0 : (int) s.size() - 1);
        }
        int markerAt (float x) const
        {
            if (! kit->hasSample()) return -1;
            int best = -1;
            float bd = 5.0f;
            for (int i = 1; i < (int) kit->slices.size(); ++i)
            {
                const float d = std::abs (xFor ((double) kit->slices[(size_t) i].start) - x);
                if (d < bd) { bd = d; best = i; }
            }
            return best;
        }
        void centreOn (float x)
        {
            const auto o = overviewArea().toFloat();
            const double total = (double) kit->sample->audio.getNumSamples();
            const double f = jlimit (0.0, 1.0, (double) ((x - o.getX()) / o.getWidth())) * total;
            viewStart = jlimit (0.0, jmax (0.0, total - viewLen), f - viewLen * 0.5);
            repaint();
        }

        void showMenu (const MouseEvent& e)
        {
            const double frame = frameFor (e.position.x);
            const int marker = markerAt (e.position.x);
            const int s = sliceAt (frame);
            PopupMenu m;
            m.addItem (1, "Add marker here", waveArea().contains (e.getPosition()));
            m.addItem (2, "Remove marker", marker > 0);
            m.addSeparator();
            m.addItem (3, "Merge with previous slice", s > 0);
            m.addItem (4, "Merge with next slice", s >= 0 && s + 1 < (int) kit->slices.size());
            m.addSeparator();
            m.addItem (5, "Reset slice settings", s >= 0);
            m.addItem (6, "Zoom to fit");
            m.showMenuAsync (PopupMenu::Options().withTargetComponent (this).withMousePosition(),
                             [this, frame, marker, s] (int r)
            {
                switch (r)
                {
                    case 1: proc.addBoundary ((int64_t) frame); break;
                    case 2: proc.removeBoundary (marker); break;
                    case 3: proc.mergeSlices (s - 1, s); break;
                    case 4: proc.mergeSlices (s, s + 1); break;
                    case 5: proc.resetSliceParams (s); break;
                    case 6: zoomToFit(); break;
                    default: break;
                }
            });
            proc.setSelectedSlice (s);
        }

        void paintEmpty (Graphics& g, Rectangle<float> area)
        {
            using namespace colours;
            const auto c = area.getCentre();
            // dashed drop zone
            auto zone = area.reduced (18.0f, 16.0f);
            Path p;
            p.addRoundedRectangle (zone, 6.0f);
            const float dashes[] = { 4.0f, 5.0f };
            PathStrokeType (1.0f).createDashedStroke (p, p, dashes, 2);
            g.setColour (line (0.16f));
            g.fillPath (p);
            g.setColour (fg.withAlpha (0.88f));
            g.setFont (Fonts::get().make (Weight::medium, 16.0f));
            g.drawText (proc.isBusy() ? "Analysing..." : "Drop a vocal sample here", Rectangle<float> (0, c.y - 22.0f, (float) getWidth(), 22.0f), Justification::centred, false);
            g.setColour (muted);
            g.setFont (Fonts::get().make (Weight::regular, 12.5f));
            g.drawText ("WAV, AIFF, FLAC, MP3 or OGG  -  or click to browse", Rectangle<float> (0, c.y + 4.0f, (float) getWidth(), 18.0f), Justification::centred, false);
            if (proc.isBusy()) paintProgress (g, area);
        }

        void paintProgress (Graphics& g, Rectangle<float> area)
        {
            auto bar = area.removeFromBottom (3.0f).reduced (1.0f, 0.0f);
            g.setColour (colours::line (0.08f));
            g.fillRect (bar);
            g.setColour (colours::accent);
            g.fillRect (bar.withWidth (bar.getWidth() * jlimit (0.0f, 1.0f, proc.getProgress())));
        }

        void paintTimeTicks (Graphics& g, Rectangle<float> area)
        {
            const double rate = kit->sample->sampleRate;
            const double secs = viewLen / rate;
            const double steps[] = { 0.01, 0.02, 0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 20, 30, 60 };
            double step = 60;
            for (double s : steps) if (secs / s <= 12.0) { step = s; break; }
            g.setFont (Fonts::get().make (Weight::regular, 9.5f));
            const double t0 = std::ceil (viewStart / rate / step) * step;
            for (double t = t0; t * rate < viewStart + viewLen; t += step)
            {
                const float x = xFor (t * rate);
                g.setColour (colours::line (0.14f));
                g.fillRect (x, area.getBottom() - 4.0f, 1.0f, 4.0f);
                g.setColour (colours::dim);
                const String label = step < 1.0 ? String (t, step < 0.1 ? 2 : 1) + "s" : String ((int) std::round (t)) + "s";
                g.drawText (label, Rectangle<float> (x + 3.0f, area.getBottom() - 14.0f, 40.0f, 10.0f), Justification::centredLeft, false);
            }
        }

        void paintOverview (Graphics& g)
        {
            using namespace colours;
            auto o = overviewArea().toFloat();
            const double total = (double) kit->sample->audio.getNumSamples();
            g.setColour (line (0.05f));
            g.fillRoundedRectangle (o, 2.0f);
            const float mid = o.getCentreY(), h = o.getHeight() * 0.5f;
            for (int px = (int) o.getX(); px < (int) o.getRight(); ++px)
            {
                const double a = (px - o.getX()) / o.getWidth() * total, b = (px + 1 - o.getX()) / o.getWidth() * total;
                const auto [mn, mx] = cache.range (a, b);
                g.setColour (muted.withAlpha (0.55f));
                g.fillRect ((float) px, mid - mx * h, 1.0f, jmax (1.0f, (mx - mn) * h));
            }
            const float vx = o.getX() + (float) (viewStart / total) * o.getWidth();
            const float vw = jmax (3.0f, (float) (viewLen / total) * o.getWidth());
            g.setColour (fg.withAlpha (0.06f));
            g.fillRect (vx, o.getY(), vw, o.getHeight());
            g.setColour (line (0.3f));
            g.drawRect (vx, o.getY(), vw, o.getHeight(), 1.0f);
        }

        MorphemeProcessor& proc;
        KitPtr kit = std::make_shared<Kit>();
        PeakCache cache;
        double viewStart = 0.0, viewLen = 1.0;
        float displayGain = 1.0f;
        int hoverMarker = -1, dragMarker = -1;
        bool previewing = false, moved = false, overviewDrag = false, wasBusy = false;
        std::array<double, SamplerEngine::kMaxVoices> playheads {};
    };
}
