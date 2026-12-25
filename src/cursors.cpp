#include "cursors.hpp"
#include "canvas.hpp"

namespace {
    struct CursorHotspot {
        float x;
        float y;
    };

    CursorHotspot GetVirtualHotspot(ToolCursorKind kind) {
        switch (kind) {
            case ToolCursorKind::Pencil:         return { 2.5f, 21.5f };
            case ToolCursorKind::BrushIcon:      return { 2.5f, 21.5f };
            case ToolCursorKind::EraserIcon:     return { 3.5f, 20.5f };
            case ToolCursorKind::FillBucket:     return { 2.5f, 21.5f };
            case ToolCursorKind::Eyedropper:     return { 2.5f, 21.5f };
            case ToolCursorKind::ZoomIn:         return { 10.0f, 10.0f };
            case ToolCursorKind::LassoCross:     return { 10.0f, 10.0f };
            case ToolCursorKind::BrushDot:
            case ToolCursorKind::EraserDot:
            case ToolCursorKind::PrecisionCross:
            case ToolCursorKind::HandOpen:
            case ToolCursorKind::HandGrab:
            default:                             return { 12.0f, 12.0f };
        }
    }

    void DrawCursorPath(ID2D1Factory1* factory, ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br,
                        ID2D1StrokeStyle* strokeStyle,
                        const std::function<void(ID2D1GeometrySink*)>& build,
                        const D2D1_COLOR_F& fillCol, const D2D1_COLOR_F& strokeCol, float sw) {
        ComPtr<ID2D1PathGeometry> geo;
        if (FAILED(factory->CreatePathGeometry(&geo))) return;
        ComPtr<ID2D1GeometrySink> sink;
        if (FAILED(geo->Open(&sink))) return;
        build(sink.Get());
        sink->Close();
        if (fillCol.a > 0.0f) {
            br->SetColor(fillCol);
            rt->FillGeometry(geo.Get(), br);
        }
        if (strokeCol.a > 0.0f && sw > 0.0f) {
            br->SetColor(strokeCol);
            rt->DrawGeometry(geo.Get(), br, sw, strokeStyle);
        }
    }

    void RenderCursorGlyph(ID2D1Factory1* factory, ID2D1RenderTarget* rt, ID2D1SolidColorBrush* br,
                           ID2D1StrokeStyle* roundStyle, ID2D1StrokeStyle* dashStyle,
                           ToolCursorKind kind) {
        const D2D1_COLOR_F halo = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.96f);
        const D2D1_COLOR_F ink  = D2D1::ColorF(0.08f, 0.10f, 0.14f, 1.0f);
        const D2D1_COLOR_F whiteFill = D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.95f);
        const D2D1_COLOR_F blueFill  = D2D1::ColorF(0.15f, 0.44f, 0.94f, 0.98f);
        const D2D1_COLOR_F amberFill = D2D1::ColorF(0.98f, 0.78f, 0.25f, 0.95f);
        const D2D1_COLOR_F pinkFill  = D2D1::ColorF(0.95f, 0.56f, 0.64f, 0.95f);
        const D2D1_COLOR_F cyanFill  = D2D1::ColorF(0.08f, 0.72f, 0.85f, 0.90f);

        auto dualLine = [&](D2D1_POINT_2F a, D2D1_POINT_2F b, float haloW = 3.2f, float inkW = 1.45f) {
            br->SetColor(halo);
            rt->DrawLine(a, b, br, haloW, roundStyle);
            br->SetColor(ink);
            rt->DrawLine(a, b, br, inkW, roundStyle);
        };

        switch (kind) {
            case ToolCursorKind::Pencil: {
                // Body polygon pointing to bottom-left tip (2.5, 21.5)
                auto buildBody = [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(17.5f, 3.0f), D2D1_FIGURE_BEGIN_FILLED);
                    s->AddLine(D2D1::Point2F(21.0f, 6.5f));
                    s->AddLine(D2D1::Point2F(8.2f, 19.3f));
                    s->AddLine(D2D1::Point2F(2.5f, 21.5f));
                    s->AddLine(D2D1::Point2F(4.7f, 15.8f));
                    s->EndFigure(D2D1_FIGURE_END_CLOSED);
                };
                DrawCursorPath(factory, rt, br, roundStyle, buildBody, amberFill, halo, 2.8f);
                // Cone tip white
                DrawCursorPath(factory, rt, br, roundStyle, [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(4.7f, 15.8f), D2D1_FIGURE_BEGIN_FILLED);
                    s->AddLine(D2D1::Point2F(8.2f, 19.3f));
                    s->AddLine(D2D1::Point2F(2.5f, 21.5f));
                    s->EndFigure(D2D1_FIGURE_END_CLOSED);
                }, whiteFill, D2D1::ColorF(0, 0, 0, 0), 0.0f);
                // Dark graphite lead point
                DrawCursorPath(factory, rt, br, roundStyle, [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(3.6f, 18.7f), D2D1_FIGURE_BEGIN_FILLED);
                    s->AddLine(D2D1::Point2F(5.3f, 20.4f));
                    s->AddLine(D2D1::Point2F(2.5f, 21.5f));
                    s->EndFigure(D2D1_FIGURE_END_CLOSED);
                }, ink, D2D1::ColorF(0, 0, 0, 0), 0.0f);
                DrawCursorPath(factory, rt, br, roundStyle, buildBody, D2D1::ColorF(0, 0, 0, 0), ink, 1.3f);
                br->SetColor(ink);
                rt->DrawLine(D2D1::Point2F(15.2f, 5.3f), D2D1::Point2F(18.7f, 8.8f), br, 1.2f, roundStyle);
                rt->DrawLine(D2D1::Point2F(4.7f, 15.8f), D2D1::Point2F(8.2f, 19.3f), br, 1.1f, roundStyle);
                break;
            }

            case ToolCursorKind::BrushIcon: {
                // Handle pointing top-right to bristle tip bottom-left (2.5, 21.5)
                auto buildHandle = [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(19.2f, 3.0f), D2D1_FIGURE_BEGIN_FILLED);
                    s->AddLine(D2D1::Point2F(21.2f, 5.0f));
                    s->AddLine(D2D1::Point2F(11.6f, 15.4f));
                    s->AddLine(D2D1::Point2F(8.8f, 12.6f));
                    s->EndFigure(D2D1_FIGURE_END_CLOSED);
                };
                auto buildBristle = [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(8.8f, 12.6f), D2D1_FIGURE_BEGIN_FILLED);
                    s->AddLine(D2D1::Point2F(11.6f, 15.4f));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(9.8f, 19.8f),
                                                     D2D1::Point2F(5.6f, 21.2f),
                                                     D2D1::Point2F(2.5f, 21.5f)));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(3.0f, 18.2f),
                                                     D2D1::Point2F(5.2f, 13.8f),
                                                     D2D1::Point2F(8.8f, 12.6f)));
                    s->EndFigure(D2D1_FIGURE_END_CLOSED);
                };
                DrawCursorPath(factory, rt, br, roundStyle, buildHandle, whiteFill, halo, 2.8f);
                DrawCursorPath(factory, rt, br, roundStyle, buildBristle, ink, halo, 2.6f);
                DrawCursorPath(factory, rt, br, roundStyle, buildHandle, D2D1::ColorF(0, 0, 0, 0), ink, 1.3f);
                DrawCursorPath(factory, rt, br, roundStyle, buildBristle, blueFill, ink, 1.25f);
                break;
            }

            case ToolCursorKind::BrushDot:
            case ToolCursorKind::EraserDot: {
                // Ultra-clean micro crosshair + center pixel dot (pairs with live radius ring)
                br->SetColor(halo);
                rt->DrawLine(D2D1::Point2F(7.0f, 12.0f), D2D1::Point2F(9.8f, 12.0f), br, 2.6f, roundStyle);
                rt->DrawLine(D2D1::Point2F(14.2f, 12.0f), D2D1::Point2F(17.0f, 12.0f), br, 2.6f, roundStyle);
                rt->DrawLine(D2D1::Point2F(12.0f, 7.0f), D2D1::Point2F(12.0f, 9.8f), br, 2.6f, roundStyle);
                rt->DrawLine(D2D1::Point2F(12.0f, 14.2f), D2D1::Point2F(12.0f, 17.0f), br, 2.6f, roundStyle);
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(12.0f, 12.0f), 1.55f, 1.55f), br);

                br->SetColor(ink);
                rt->DrawLine(D2D1::Point2F(7.0f, 12.0f), D2D1::Point2F(9.8f, 12.0f), br, 1.15f, roundStyle);
                rt->DrawLine(D2D1::Point2F(14.2f, 12.0f), D2D1::Point2F(17.0f, 12.0f), br, 1.15f, roundStyle);
                rt->DrawLine(D2D1::Point2F(12.0f, 7.0f), D2D1::Point2F(12.0f, 9.8f), br, 1.15f, roundStyle);
                rt->DrawLine(D2D1::Point2F(12.0f, 14.2f), D2D1::Point2F(12.0f, 17.0f), br, 1.15f, roundStyle);
                rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(12.0f, 12.0f), 0.9f, 0.9f), br);
                break;
            }

            case ToolCursorKind::EraserIcon: {
                auto buildEraser = [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(14.0f, 4.5f), D2D1_FIGURE_BEGIN_FILLED);
                    s->AddLine(D2D1::Point2F(20.5f, 11.0f));
                    s->AddLine(D2D1::Point2F(11.0f, 20.5f));
                    s->AddLine(D2D1::Point2F(3.5f, 20.5f));
                    s->AddLine(D2D1::Point2F(3.5f, 15.0f));
                    s->EndFigure(D2D1_FIGURE_END_CLOSED);
                };
                DrawCursorPath(factory, rt, br, roundStyle, buildEraser, whiteFill, halo, 2.8f);
                DrawCursorPath(factory, rt, br, roundStyle, [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(14.0f, 4.5f), D2D1_FIGURE_BEGIN_FILLED);
                    s->AddLine(D2D1::Point2F(20.5f, 11.0f));
                    s->AddLine(D2D1::Point2F(15.2f, 16.3f));
                    s->AddLine(D2D1::Point2F(8.7f, 9.8f));
                    s->EndFigure(D2D1_FIGURE_END_CLOSED);
                }, pinkFill, D2D1::ColorF(0, 0, 0, 0), 0.0f);
                DrawCursorPath(factory, rt, br, roundStyle, buildEraser, D2D1::ColorF(0, 0, 0, 0), ink, 1.35f);
                br->SetColor(ink);
                rt->DrawLine(D2D1::Point2F(8.7f, 9.8f), D2D1::Point2F(15.2f, 16.3f), br, 1.2f, roundStyle);
                break;
            }

            case ToolCursorKind::FillBucket: {
                // Tilted paint bucket body
                auto buildBucket = [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(12.8f, 4.5f), D2D1_FIGURE_BEGIN_FILLED);
                    s->AddLine(D2D1::Point2F(20.8f, 12.5f));
                    s->AddLine(D2D1::Point2F(12.6f, 20.5f));
                    s->AddLine(D2D1::Point2F(4.6f, 12.5f));
                    s->EndFigure(D2D1_FIGURE_END_CLOSED);
                };
                // Pouring drop hitting bottom-left tip (2.5, 21.5)
                auto buildDrop = [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(4.4f, 13.8f), D2D1_FIGURE_BEGIN_FILLED);
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(6.2f, 17.5f),
                                                     D2D1::Point2F(5.6f, 21.5f),
                                                     D2D1::Point2F(2.5f, 21.5f)));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(1.0f, 19.6f),
                                                     D2D1::Point2F(2.4f, 16.4f),
                                                     D2D1::Point2F(4.4f, 13.8f)));
                    s->EndFigure(D2D1_FIGURE_END_CLOSED);
                };
                DrawCursorPath(factory, rt, br, roundStyle, buildBucket, whiteFill, halo, 2.8f);
                DrawCursorPath(factory, rt, br, roundStyle, buildDrop, blueFill, halo, 2.4f);
                // Bucket handle arc
                br->SetColor(halo);
                DrawCursorPath(factory, rt, br, roundStyle, [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(9.5f, 7.8f), D2D1_FIGURE_BEGIN_HOLLOW);
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(9.5f, 2.2f),
                                                     D2D1::Point2F(16.0f, 2.2f),
                                                     D2D1::Point2F(16.0f, 7.8f)));
                    s->EndFigure(D2D1_FIGURE_END_OPEN);
                }, D2D1::ColorF(0, 0, 0, 0), halo, 2.6f);
                DrawCursorPath(factory, rt, br, roundStyle, [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(9.5f, 7.8f), D2D1_FIGURE_BEGIN_HOLLOW);
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(9.5f, 2.2f),
                                                     D2D1::Point2F(16.0f, 2.2f),
                                                     D2D1::Point2F(16.0f, 7.8f)));
                    s->EndFigure(D2D1_FIGURE_END_OPEN);
                }, D2D1::ColorF(0, 0, 0, 0), ink, 1.25f);
                // Paint strip inside tilted bucket
                DrawCursorPath(factory, rt, br, roundStyle, [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(4.6f, 12.5f), D2D1_FIGURE_BEGIN_FILLED);
                    s->AddLine(D2D1::Point2F(19.0f, 12.5f));
                    s->AddLine(D2D1::Point2F(12.6f, 20.5f));
                    s->EndFigure(D2D1_FIGURE_END_CLOSED);
                }, blueFill, D2D1::ColorF(0, 0, 0, 0), 0.0f);
                DrawCursorPath(factory, rt, br, roundStyle, buildBucket, D2D1::ColorF(0, 0, 0, 0), ink, 1.35f);
                DrawCursorPath(factory, rt, br, roundStyle, buildDrop, blueFill, ink, 1.15f);
                break;
            }

            case ToolCursorKind::Eyedropper: {
                // Glass pipette tube pointing to tip (2.5, 21.5)
                auto buildTube = [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(13.2f, 8.2f), D2D1_FIGURE_BEGIN_FILLED);
                    s->AddLine(D2D1::Point2F(15.8f, 10.8f));
                    s->AddLine(D2D1::Point2F(6.2f, 20.4f));
                    s->AddLine(D2D1::Point2F(2.5f, 21.5f));
                    s->AddLine(D2D1::Point2F(3.6f, 17.8f));
                    s->EndFigure(D2D1_FIGURE_END_CLOSED);
                };
                auto buildBulb = [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(12.0f, 7.0f), D2D1_FIGURE_BEGIN_FILLED);
                    s->AddLine(D2D1::Point2F(16.6f, 2.8f));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(18.6f, 1.5f),
                                                     D2D1::Point2F(22.5f, 5.4f),
                                                     D2D1::Point2F(21.2f, 7.4f)));
                    s->AddLine(D2D1::Point2F(17.0f, 12.0f));
                    s->EndFigure(D2D1_FIGURE_END_CLOSED);
                };
                DrawCursorPath(factory, rt, br, roundStyle, buildTube, whiteFill, halo, 2.8f);
                DrawCursorPath(factory, rt, br, roundStyle, buildBulb, ink, halo, 2.8f);
                // Sampled cyan droplet inside tip
                DrawCursorPath(factory, rt, br, roundStyle, [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(6.6f, 14.8f), D2D1_FIGURE_BEGIN_FILLED);
                    s->AddLine(D2D1::Point2F(9.2f, 17.4f));
                    s->AddLine(D2D1::Point2F(6.2f, 20.4f));
                    s->AddLine(D2D1::Point2F(2.5f, 21.5f));
                    s->AddLine(D2D1::Point2F(3.6f, 17.8f));
                    s->EndFigure(D2D1_FIGURE_END_CLOSED);
                }, cyanFill, D2D1::ColorF(0, 0, 0, 0), 0.0f);
                DrawCursorPath(factory, rt, br, roundStyle, buildTube, D2D1::ColorF(0, 0, 0, 0), ink, 1.3f);
                DrawCursorPath(factory, rt, br, roundStyle, buildBulb, ink, ink, 1.2f);
                // Crossguard collar
                dualLine(D2D1::Point2F(11.0f, 6.2f), D2D1::Point2F(17.8f, 13.0f), 3.0f, 1.5f);
                break;
            }

            case ToolCursorKind::ZoomIn: {
                D2D1_ELLIPSE lens = D2D1::Ellipse(D2D1::Point2F(10.0f, 10.0f), 6.2f, 6.2f);
                // Handle
                dualLine(D2D1::Point2F(14.5f, 14.5f), D2D1::Point2F(20.5f, 20.5f), 4.0f, 2.2f);
                // Lens halo + fill + stroke
                br->SetColor(halo);
                rt->DrawEllipse(lens, br, 3.2f);
                br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.42f));
                rt->FillEllipse(lens, br);
                br->SetColor(ink);
                rt->DrawEllipse(lens, br, 1.55f);
                // '+' sign centered in lens
                dualLine(D2D1::Point2F(7.2f, 10.0f), D2D1::Point2F(12.8f, 10.0f), 2.5f, 1.3f);
                dualLine(D2D1::Point2F(10.0f, 7.2f), D2D1::Point2F(10.0f, 12.8f), 2.5f, 1.3f);
                break;
            }

            case ToolCursorKind::PrecisionCross: {
                dualLine(D2D1::Point2F(3.0f, 12.0f), D2D1::Point2F(9.5f, 12.0f), 3.0f, 1.25f);
                dualLine(D2D1::Point2F(14.5f, 12.0f), D2D1::Point2F(21.0f, 12.0f), 3.0f, 1.25f);
                dualLine(D2D1::Point2F(12.0f, 3.0f), D2D1::Point2F(12.0f, 9.5f), 3.0f, 1.25f);
                dualLine(D2D1::Point2F(12.0f, 14.5f), D2D1::Point2F(12.0f, 21.0f), 3.0f, 1.25f);
                break;
            }

            case ToolCursorKind::LassoCross: {
                dualLine(D2D1::Point2F(3.0f, 10.0f), D2D1::Point2F(7.6f, 10.0f), 2.8f, 1.2f);
                dualLine(D2D1::Point2F(12.4f, 10.0f), D2D1::Point2F(17.0f, 10.0f), 2.8f, 1.2f);
                dualLine(D2D1::Point2F(10.0f, 3.0f), D2D1::Point2F(10.0f, 7.6f), 2.8f, 1.2f);
                dualLine(D2D1::Point2F(10.0f, 12.4f), D2D1::Point2F(10.0f, 17.0f), 2.8f, 1.2f);
                // Small lasso loop badge in bottom-right
                D2D1_ELLIPSE loop = D2D1::Ellipse(D2D1::Point2F(18.0f, 17.6f), 3.9f, 2.8f);
                br->SetColor(halo);
                rt->DrawEllipse(loop, br, 2.8f);
                br->SetColor(ink);
                rt->DrawEllipse(loop, br, 1.25f, dashStyle);
                dualLine(D2D1::Point2F(15.6f, 19.6f), D2D1::Point2F(14.0f, 22.0f), 2.5f, 1.15f);
                break;
            }

            case ToolCursorKind::HandOpen: {
                auto buildHand = [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(8.0f, 20.5f), D2D1_FIGURE_BEGIN_FILLED);
                    s->AddLine(D2D1::Point2F(4.6f, 14.5f));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(3.5f, 12.6f), D2D1::Point2F(5.7f, 11.4f), D2D1::Point2F(6.9f, 13.0f)));
                    s->AddLine(D2D1::Point2F(8.4f, 14.9f));
                    s->AddLine(D2D1::Point2F(8.4f, 5.2f));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(8.4f, 3.6f), D2D1::Point2F(10.6f, 3.6f), D2D1::Point2F(10.6f, 5.2f)));
                    s->AddLine(D2D1::Point2F(10.6f, 10.6f));
                    s->AddLine(D2D1::Point2F(11.1f, 3.8f));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(11.2f, 2.2f), D2D1::Point2F(13.4f, 2.2f), D2D1::Point2F(13.4f, 3.9f)));
                    s->AddLine(D2D1::Point2F(13.4f, 10.6f));
                    s->AddLine(D2D1::Point2F(14.1f, 4.9f));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(14.2f, 3.3f), D2D1::Point2F(16.4f, 3.5f), D2D1::Point2F(16.3f, 5.1f)));
                    s->AddLine(D2D1::Point2F(15.8f, 11.2f));
                    s->AddLine(D2D1::Point2F(16.8f, 7.6f));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(17.2f, 6.2f), D2D1::Point2F(19.2f, 6.8f), D2D1::Point2F(18.8f, 8.2f)));
                    s->AddLine(D2D1::Point2F(17.4f, 15.8f));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(16.8f, 18.8f), D2D1::Point2F(15.0f, 20.5f), D2D1::Point2F(13.0f, 20.5f)));
                    s->EndFigure(D2D1_FIGURE_END_CLOSED);
                };
                DrawCursorPath(factory, rt, br, roundStyle, buildHand, whiteFill, halo, 2.4f);
                DrawCursorPath(factory, rt, br, roundStyle, buildHand, D2D1::ColorF(0, 0, 0, 0), ink, 1.35f);
                break;
            }

            case ToolCursorKind::HandGrab: {
                auto buildFist = [](ID2D1GeometrySink* s) {
                    s->BeginFigure(D2D1::Point2F(8.0f, 20.2f), D2D1_FIGURE_BEGIN_FILLED);
                    s->AddLine(D2D1::Point2F(5.5f, 16.0f));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(4.4f, 14.2f), D2D1::Point2F(6.2f, 12.6f), D2D1::Point2F(7.6f, 13.6f)));
                    s->AddLine(D2D1::Point2F(7.6f, 10.6f));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(7.6f, 8.6f), D2D1::Point2F(10.2f, 8.6f), D2D1::Point2F(10.2f, 10.4f)));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(10.2f, 8.0f), D2D1::Point2F(13.0f, 8.0f), D2D1::Point2F(13.0f, 10.1f)));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(13.0f, 8.4f), D2D1::Point2F(15.6f, 8.4f), D2D1::Point2F(15.6f, 10.4f)));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(15.6f, 9.2f), D2D1::Point2F(18.1f, 9.4f), D2D1::Point2F(18.0f, 11.4f)));
                    s->AddLine(D2D1::Point2F(17.5f, 16.2f));
                    s->AddBezier(D2D1::BezierSegment(D2D1::Point2F(17.0f, 18.8f), D2D1::Point2F(15.2f, 20.2f), D2D1::Point2F(13.0f, 20.2f)));
                    s->EndFigure(D2D1_FIGURE_END_CLOSED);
                };
                DrawCursorPath(factory, rt, br, roundStyle, buildFist, whiteFill, halo, 2.4f);
                DrawCursorPath(factory, rt, br, roundStyle, buildFist, D2D1::ColorF(0, 0, 0, 0), ink, 1.35f);
                br->SetColor(ink);
                rt->DrawLine(D2D1::Point2F(10.2f, 10.4f), D2D1::Point2F(10.2f, 13.8f), br, 1.15f, roundStyle);
                rt->DrawLine(D2D1::Point2F(13.0f, 10.1f), D2D1::Point2F(13.0f, 13.8f), br, 1.15f, roundStyle);
                rt->DrawLine(D2D1::Point2F(15.6f, 10.4f), D2D1::Point2F(15.6f, 13.8f), br, 1.15f, roundStyle);
                break;
            }

            default:
                break;
        }
    }
}

ToolCursorManager::~ToolCursorManager() {
    Destroy();
}

void ToolCursorManager::Destroy() {
    for (HCURSOR& cur : m_cursors) {
        if (cur) {
            DestroyCursor(cur);
            cur = nullptr;
        }
    }
}

bool ToolCursorManager::Initialize(ID2D1Factory1* d2dFactory, float dpiScale) {
    m_d2dFactory = d2dFactory;
    m_dpiScale = std::max(1.0f, dpiScale);
    RebuildAll();
    return m_d2dFactory != nullptr;
}

void ToolCursorManager::UpdateDpi(float dpiScale) {
    float clamped = std::max(1.0f, dpiScale);
    if (std::fabs(clamped - m_dpiScale) < 0.05f && m_cursors[0] != nullptr) return;
    m_dpiScale = clamped;
    RebuildAll();
}

HCURSOR ToolCursorManager::Get(ToolCursorKind kind) const {
    size_t idx = static_cast<size_t>(kind);
    if (idx < m_cursors.size() && m_cursors[idx]) return m_cursors[idx];
    return LoadCursorW(nullptr, IDC_CROSS);
}

void ToolCursorManager::RebuildAll() {
    Destroy();
    if (!m_d2dFactory) return;

    ComPtr<IWICImagingFactory> wicFactory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&wicFactory))) || !wicFactory) {
        return;
    }

    D2D1_STROKE_STYLE_PROPERTIES roundProps = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
    ComPtr<ID2D1StrokeStyle> roundStyle;
    m_d2dFactory->CreateStrokeStyle(roundProps, nullptr, 0, &roundStyle);

    float dashes[] = { 2.2f, 1.8f };
    D2D1_STROKE_STYLE_PROPERTIES dashProps = D2D1::StrokeStyleProperties(
        D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND,
        10.0f, D2D1_DASH_STYLE_CUSTOM, 0.0f);
    ComPtr<ID2D1StrokeStyle> dashStyle;
    m_d2dFactory->CreateStrokeStyle(dashProps, dashes, 2, &dashStyle);

    int sz = std::clamp(static_cast<int>(std::lround(32.0f * m_dpiScale)), 32, 64);
    if ((sz & 1) != 0) ++sz; // even dimension guarantees exact center hotspot

    for (size_t i = 0; i < static_cast<size_t>(ToolCursorKind::Count); ++i) {
        m_cursors[i] = CreateVectorCursor(wicFactory.Get(), roundStyle.Get(), dashStyle.Get(),
                                          static_cast<ToolCursorKind>(i), sz);
    }
}

HCURSOR ToolCursorManager::CreateVectorCursor(IWICImagingFactory* wicFactory, ID2D1StrokeStyle* roundStyle,
                                              ID2D1StrokeStyle* dashStyle, ToolCursorKind kind, int sz) {
    ComPtr<IWICBitmap> wicBmp;
    if (FAILED(wicFactory->CreateBitmap(static_cast<UINT>(sz), static_cast<UINT>(sz),
                                        GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &wicBmp))) {
        return nullptr;
    }

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_SOFTWARE,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        96.0f, 96.0f);
    ComPtr<ID2D1RenderTarget> rt;
    if (FAILED(m_d2dFactory->CreateWicBitmapRenderTarget(wicBmp.Get(), props, &rt))) {
        return nullptr;
    }

    ComPtr<ID2D1SolidColorBrush> br;
    if (FAILED(rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &br))) {
        return nullptr;
    }

    rt->BeginDraw();
    rt->Clear(D2D1::ColorF(0, 0, 0, 0));
    rt->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    float scale = static_cast<float>(sz) / 24.0f;
    rt->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale));
    RenderCursorGlyph(m_d2dFactory, rt.Get(), br.Get(), roundStyle, dashStyle, kind);
    if (FAILED(rt->EndDraw())) return nullptr;

    std::vector<uint32_t> pbgra(static_cast<size_t>(sz) * static_cast<size_t>(sz), 0u);
    WICRect rc = { 0, 0, sz, sz };
    if (FAILED(wicBmp->CopyPixels(&rc, static_cast<UINT>(sz * 4),
                                  static_cast<UINT>(pbgra.size() * sizeof(uint32_t)),
                                  reinterpret_cast<BYTE*>(pbgra.data())))) {
        return nullptr;
    }

    BITMAPV5HEADER bi = {};
    bi.bV5Size = sizeof(BITMAPV5HEADER);
    bi.bV5Width = sz;
    bi.bV5Height = -sz; // top-down
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask   = 0x00FF0000u;
    bi.bV5GreenMask = 0x0000FF00u;
    bi.bV5BlueMask  = 0x000000FFu;
    bi.bV5AlphaMask = 0xFF000000u;

    void* bits = nullptr;
    HDC hdc = GetDC(nullptr);
    HBITMAP hbmColor = CreateDIBSection(hdc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, hdc);
    if (!hbmColor || !bits) {
        if (hbmColor) DeleteObject(hbmColor);
        return nullptr;
    }

    uint32_t* dst = static_cast<uint32_t*>(bits);
    for (size_t i = 0; i < pbgra.size(); ++i) {
        dst[i] = Pixel::FromPremultiplied(pbgra[i]);
    }

    int maskStride = ((sz + 31) / 32) * 4;
    std::vector<uint8_t> maskBits(static_cast<size_t>(maskStride) * static_cast<size_t>(sz), 0u);
    HBITMAP hbmMask = CreateBitmap(sz, sz, 1, 1, maskBits.data());
    if (!hbmMask) {
        DeleteObject(hbmColor);
        return nullptr;
    }

    CursorHotspot vh = GetVirtualHotspot(kind);
    ICONINFO ii = {};
    ii.fIcon = FALSE;
    ii.xHotspot = static_cast<DWORD>(std::clamp(static_cast<int>(std::lround(vh.x * scale)), 0, sz - 1));
    ii.yHotspot = static_cast<DWORD>(std::clamp(static_cast<int>(std::lround(vh.y * scale)), 0, sz - 1));
    ii.hbmMask = hbmMask;
    ii.hbmColor = hbmColor;

    HCURSOR hCur = CreateIconIndirect(&ii);
    DeleteObject(hbmColor);
    DeleteObject(hbmMask);
    return hCur;
}
