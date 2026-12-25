#include "core/shape.hpp"
#include "core/shape_presets.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <locale>
#include <vector>

static void expect(bool ok, const char* message) {
    if (!ok) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

static std::vector<studio::ShapePoint> ellipse(float x, float y, float rx, float ry) {
    std::vector<studio::ShapePoint> points;
    for (int i = 0; i <= 192; ++i) {
        const double angle = 6.283185307179586 * i / 192.;
        points.push_back({x + rx * static_cast<float>(std::cos(angle)),
                          y + ry * static_cast<float>(std::sin(angle))});
    }
    return points;
}

int main() {
    using namespace studio;
    const Shape builtin;
    expect(!builtin.custom() && builtin.encode().empty(), "default shape uses the built-in contour");
    expect(Shape::decode(L"") == builtin, "empty settings preserve the built-in contour");
    expect(!selected_shape_preset(builtin), "built-in contour has no geometric selection");
    for (const auto preset : shape_presets) {
        const auto shape = make_shape_preset(preset);
        expect(shape.custom(), "each preset supplies 128 bounded radii");
        expect(Shape::decode(shape.encode()) == shape, "preset round trip preserves geometry");
        expect(selected_shape_preset(Shape::decode(shape.encode())) == preset,
               "preset selection survives settings round trip");
        auto drawn = shape;
        drawn.radii[7] -= .001f;
        expect(!selected_shape_preset(drawn), "a changed freehand contour clears preset selection");
    }
    const auto near = [](float a, float b) { return std::abs(a - b) < .00001f; };
    const auto disc = make_shape_preset(ShapePreset::Circle);
    expect(std::all_of(disc.radii.begin(), disc.radii.end(), [](float r) { return r == 1.f; }),
           "circle has constant radius");
    const auto square = make_shape_preset(ShapePreset::Square);
    expect(near(square.radii[0], std::sqrt(.5f)) && near(square.radii[16], 1.f) &&
               near(square.radii[32], square.radii[0]), "square has horizontal and vertical sides");
    const auto diamond = make_shape_preset(ShapePreset::Diamond);
    expect(near(diamond.radii[0], 1.f) && near(diamond.radii[16], std::sqrt(.5f)),
           "diamond has vertices on the axes");
    const auto triangle = make_shape_preset(ShapePreset::Triangle);
    expect(near(triangle.radii[96], 1.f) && near(triangle.radii[32], .5f) &&
               near(triangle.radii[0], 1.f / std::sqrt(3.f)),
           "equilateral triangle has an upright vertex and a horizontal base");
    const auto pentagon = make_shape_preset(ShapePreset::Pentagon);
    expect(near(pentagon.radii[96], 1.f) && near(pentagon.radii[32], std::cos(3.141592653589793f / 5.f)),
           "regular pentagon keeps the circumradius and apothem");
    const auto hexagon = make_shape_preset(ShapePreset::Hexagon);
    expect(near(hexagon.radii[96], 1.f) && near(hexagon.radii[0], std::sqrt(.75f)),
           "regular hexagon keeps the circumradius and apothem");

    Shape profile;
    for (size_t i = 0; i < profile.radii.size(); ++i)
        profile.radii[i] = .25f + .75f * static_cast<float>(i) / 127.f;
    expect(profile.custom(), "complete bounded profile is custom");
    expect(Shape::decode(profile.encode()) == profile, "shape round trip preserves every float");
    Shape independent = profile;
    independent.radii[12] = .5f;
    expect(independent != profile && profile.radii[12] != .5f, "shape copies own their radii");

    for (const auto& text : {L"v2;1", L"garbage", L"v1;nan", L"v1;inf", L"v1;-1", L"v1;1"})
        expect(Shape::decode(text) == builtin, "malformed or incomplete shape falls back");
    auto encoded = profile.encode();
    expect(Shape::decode(encoded + L",1") == builtin, "extra samples are rejected");
    expect(Shape::decode(encoded + L"junk") == builtin, "trailing garbage is rejected");
    expect(Shape::decode(std::wstring(5000, L'1')) == builtin, "oversized settings are rejected");
    auto broken = profile;
    broken.radii[4] = std::numeric_limits<float>::quiet_NaN();
    expect(!broken.custom() && broken.encode().empty(), "nonfinite in-memory shape is not persisted");
    broken = profile;
    broken.radii[4] = .249f;
    expect(!broken.custom(), "radii below the safe minimum are invalid");
    broken.radii[4] = 1.001f;
    expect(!broken.custom(), "radii above the safe maximum are invalid");
    broken = profile;
    broken.radii[4] = 0;
    expect(!broken.custom(), "partially initialized profile cannot become a custom contour");
    auto out_of_range = profile.encode();
    out_of_range.replace(3, out_of_range.find(L',') - 3, L"1.1");
    expect(Shape::decode(out_of_range) == builtin, "out-of-range persisted sample falls back");

    struct CommaDecimal : std::numpunct<wchar_t> {
        wchar_t do_decimal_point() const override { return L','; }
    };
    const auto previous_locale = std::locale();
    std::locale::global(std::locale(previous_locale, new CommaDecimal));
    expect(Shape::decode(profile.encode()) == profile, "serialization ignores the user's numeric locale");
    std::locale::global(previous_locale);

    const auto circle = Shape::from_points(ellipse(180, 180, 90, 90));
    expect(circle && circle->custom(), "closed freehand circle creates a shape");
    for (const auto radius : circle->radii)
        expect(radius > .997f && radius <= 1.f, "circle stays round after sampling and smoothing");

    const auto original = ellipse(130, 145, 75, 110);
    const auto oval = Shape::from_points(original);
    const auto moved = Shape::from_points(ellipse(630, -455, 75, 110));
    expect(oval && moved, "off-center drawings remain valid");
    for (size_t i = 0; i < oval->radii.size(); ++i)
        expect(std::abs(oval->radii[i] - moved->radii[i]) < .0001f, "translation does not change the outline");
    expect(oval->radii[0] < oval->radii[32], "ellipse keeps its orientation and proportions");
    auto reversed = original;
    std::reverse(reversed.begin(), reversed.end());
    const auto backwards = Shape::from_points(reversed);
    expect(backwards.has_value(), "clockwise and counterclockwise drawings work");
    for (size_t i = 0; i < oval->radii.size(); ++i)
        expect(std::abs(oval->radii[i] - backwards->radii[i]) < .0001f, "stroke direction does not change the outline");

    const std::vector<ShapePoint> rectangle{{20, 20}, {220, 20}, {220, 100}, {20, 100}};
    const auto box = Shape::from_points(rectangle);
    expect(box && box->custom(), "sparse input closes and interpolates its edges");
    const auto thin = Shape::from_points(ellipse(0, 0, 120, 10));
    expect(thin.has_value(), "thin but nondegenerate contours work");
    for (const auto radius : thin->radii)
        expect(std::isfinite(radius) && radius >= .25f && radius <= 1.f, "generated radii stay in safe bounds");

    expect(!Shape::from_points({}), "empty stroke is invalid");
    expect(!Shape::from_points(ellipse(20, 20, 2, 2)), "tiny stroke is invalid");
    const std::vector<ShapePoint> line{{0, 0}, {100, 100}, {200, 200}};
    expect(!Shape::from_points(line), "straight stroke cannot replace the saved outline");
    const std::vector<ShapePoint> repeated(20, ShapePoint{40, 40});
    expect(!Shape::from_points(repeated), "stationary stroke is invalid");
    auto bad_points = original;
    bad_points[10].x = std::numeric_limits<float>::infinity();
    expect(!Shape::from_points(bad_points), "nonfinite stroke is rejected safely");
    bad_points = original;
    bad_points[10].x = 1.e20f;
    expect(!Shape::from_points(bad_points), "unreasonable coordinates cannot overflow geometry");
}
