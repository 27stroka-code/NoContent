#pragma once
#include <array>
#include <string>
#include <vector>
namespace nc::color {
enum class Space { srgb, linear, hsv, hsl, oklab, oklch };
enum class HuePath { shortest, increasing, decreasing, longest };
template<Space S> struct ColorRGBA { double x=0,y=0,z=0,alpha=1; };
using ColorSRGB=ColorRGBA<Space::srgb>;
using ColorLinear=ColorRGBA<Space::linear>;
using ColorHSV=ColorRGBA<Space::hsv>;
using ColorHSL=ColorRGBA<Space::hsl>;
using ColorOKLab=ColorRGBA<Space::oklab>;
using ColorOKLCH=ColorRGBA<Space::oklch>;
struct ColorTemperature { double kelvin=6500; };
struct Color {
    Space space=Space::linear;
    double x=0,y=0,z=0,alpha=1;
    bool premultiplied=false;
};
const char* name(Space);
Space space(const std::string&);
HuePath huePath(const std::string&);
void validate(const Color&);
double decodeSRGB(double); // Signed extended sRGB; no SDR clamp.
double encodeSRGB(double);
Color hex(const std::string&);
Color convert(Color,Space);
Color temperature(ColorTemperature);
Color mix(Color,Color,double,Space=Space::linear,HuePath=HuePath::shortest,bool premultiply=false);
Color clamp(Color); // Explicit SDR RGB gamut clipping only.
Color premultiply(Color);
Color unpremultiply(Color);
ColorLinear toLinear(ColorSRGB);
ColorSRGB toSRGB(ColorLinear);
struct Stop { double position; Color color; };
class Gradient {
public:
    Gradient(std::vector<Stop>,Space=Space::oklab,HuePath=HuePath::shortest,bool premultiply=false);
    Color sample(double) const;
private:
    std::vector<Stop> stops_;
    Space space_; HuePath hue_; bool premultiply_;
};
class Animation {
public:
    Animation(Gradient,double duration,bool loop=false,bool pingPong=false);
    Color sample(double elapsed) const;
private:
    Gradient gradient_; double duration_; bool loop_,pingPong_;
};
}
