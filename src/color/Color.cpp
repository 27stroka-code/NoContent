#include "Color.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace nc::color {
namespace {
constexpr double pi=3.14159265358979323846;
void need(bool v,const char* e){if(!v)throw std::invalid_argument(e);}
double hue(double h){h=std::fmod(h,360.);return h<0?h+360:h;}
Color rgb(double r,double g,double b,double a=1){return {Space::srgb,r,g,b,a};}
double interpolateHue(double a,double b,double t,HuePath path){
    a=hue(a);b=hue(b);double d=hue(b-a);
    if(path==HuePath::decreasing&&d>0)d-=360;
    else if(path==HuePath::shortest&&d>180)d-=360;
    else if(path==HuePath::longest){if(d==0)d=360;else if(d<180)d-=360;}
    return hue(a+t*d);
}
}
const char* name(Space s){switch(s){case Space::srgb:return "srgb";case Space::linear:return "linear";case Space::hsv:return "hsv";case Space::hsl:return "hsl";case Space::oklab:return "oklab";case Space::oklch:return "oklch";}throw std::invalid_argument("invalid_color_space");}
Space space(const std::string&s){for(auto v:{Space::srgb,Space::linear,Space::hsv,Space::hsl,Space::oklab,Space::oklch})if(s==name(v))return v;throw std::invalid_argument("invalid_color_space");}
HuePath huePath(const std::string&s){if(s=="shortest")return HuePath::shortest;if(s=="increasing")return HuePath::increasing;if(s=="decreasing")return HuePath::decreasing;if(s=="longest")return HuePath::longest;throw std::invalid_argument("invalid_hue_path");}
void validate(const Color&c){
    name(c.space);
    need(std::isfinite(c.x)&&std::isfinite(c.y)&&std::isfinite(c.z)&&std::max({std::abs(c.x),std::abs(c.y),std::abs(c.z)})<=1e6,"invalid_color_components");
    need(std::isfinite(c.alpha)&&c.alpha>=0&&c.alpha<=1,"invalid_color_alpha");
    if(c.space==Space::hsv||c.space==Space::hsl)need(c.y>=0&&c.y<=1&&c.z>=0&&c.z<=1,"hsv_hsl_requires_sdr");
    if(c.space==Space::oklch)need(c.y>=0,"negative_chroma");
    need(!c.premultiplied||c.space==Space::linear,"premultiplied_requires_linear");
}
double decodeSRGB(double x){need(std::isfinite(x),"nonfinite_color");double a=std::abs(x);double out=std::copysign(a<=.04045?a/12.92:std::pow((a+.055)/1.055,2.4),x);need(std::isfinite(out),"color_arithmetic_overflow");return out;}
double encodeSRGB(double x){need(std::isfinite(x),"nonfinite_color");double a=std::abs(x);double out=std::copysign(a<=.0031308?12.92*a:1.055*std::pow(a,1/2.4)-.055,x);need(std::isfinite(out),"color_arithmetic_overflow");return out;}
Color hex(const std::string&s){
    need(s.size()==4||s.size()==5||s.size()==7||s.size()==9,"invalid_hex_length");need(s[0]=='#',"hex_requires_hash");
    auto digit=[](char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;throw std::invalid_argument("invalid_hex_digit");};
    double v[4]={0,0,0,1};bool shortForm=s.size()<6;auto count=(s.size()-1)/(shortForm?1:2);
    for(std::size_t i=0;i<count;++i){int n=shortForm?digit(s[1+i])*17:digit(s[1+2*i])*16+digit(s[2+2*i]);v[i]=n/255.;}
    return rgb(v[0],v[1],v[2],v[3]);
}
Color convert(Color c,Space target){
    validate(c);need(!c.premultiplied,"unpremultiply_before_conversion");name(target);
    if(c.space==target)return c;
    const auto alpha=c.alpha;
    Color linear;
    if(c.space==Space::linear)linear=c;
    else if(c.space==Space::srgb)linear={Space::linear,decodeSRGB(c.x),decodeSRGB(c.y),decodeSRGB(c.z),alpha};
    else if(c.space==Space::oklab||c.space==Space::oklch){
        if(c.space==Space::oklch){double h=hue(c.z)*pi/180; c={Space::oklab,c.x,c.y*std::cos(h),c.y*std::sin(h),alpha};}
        double l=c.x+.3963377774*c.y+.2158037573*c.z,m=c.x-.1055613458*c.y-.0638541728*c.z,s=c.x-.0894841775*c.y-1.2914855480*c.z;
        l=l*l*l;m=m*m*m;s=s*s*s;
        linear={Space::linear,4.0767416621*l-3.3077115913*m+.2309699292*s,-1.2684380046*l+2.6097574011*m-.3413193965*s,-.0041960863*l-.7034186147*m+1.7076147010*s,alpha};
    }else{
        double h=hue(c.x)/60, chroma=c.space==Space::hsv?c.z*c.y:(1-std::abs(2*c.z-1))*c.y;
        double x=chroma*(1-std::abs(std::fmod(h,2)-1)),m=c.space==Space::hsv?c.z-chroma:c.z-chroma/2;
        double r=0,g=0,b=0;
        if(h<1){r=chroma;g=x;}else if(h<2){r=x;g=chroma;}else if(h<3){g=chroma;b=x;}else if(h<4){g=x;b=chroma;}else if(h<5){r=x;b=chroma;}else{r=chroma;b=x;}
        linear=convert(rgb(r+m,g+m,b+m,alpha),Space::linear);
    }
    validate(linear);
    if(target==Space::linear)return linear;
    if(target==Space::oklab||target==Space::oklch){
        double l=std::cbrt(.4122214708*linear.x+.5363325363*linear.y+.0514459929*linear.z),
               m=std::cbrt(.2119034982*linear.x+.6806995451*linear.y+.1073969566*linear.z),
               s=std::cbrt(.0883024619*linear.x+.2817188376*linear.y+.6299787005*linear.z);
        Color out{Space::oklab,.2104542553*l+.7936177850*m-.0040720468*s,1.9779984951*l-2.4285922050*m+.4505937099*s,.0259040371*l+.7827717662*m-.8086757660*s,alpha};
        if(target==Space::oklch){double chroma=std::hypot(out.y,out.z);out={target,out.x,chroma,chroma<1e-7?0:hue(std::atan2(out.z,out.y)*180/pi),alpha};}
        validate(out);return out;
    }
    auto out=rgb(encodeSRGB(linear.x),encodeSRGB(linear.y),encodeSRGB(linear.z),alpha);
    if(target==Space::srgb)return out;
    need(std::min({out.x,out.y,out.z})>=-1e-6&&std::max({out.x,out.y,out.z})<=1+1e-6,"hsv_hsl_requires_sdr");
    // Only round-off at the SDR boundary is snapped; extended RGB conversions never clamp.
    out.x=std::clamp(out.x,0.,1.);out.y=std::clamp(out.y,0.,1.);out.z=std::clamp(out.z,0.,1.);
    double hi=std::max({out.x,out.y,out.z}),lo=std::min({out.x,out.y,out.z}),d=hi-lo,h=0;
    if(d>1e-12){if(hi==out.x)h=60*std::fmod((out.y-out.z)/d,6);else if(hi==out.y)h=60*((out.z-out.x)/d+2);else h=60*((out.x-out.y)/d+4);}
    double v=target==Space::hsv?hi:(hi+lo)/2;
    double sat=d<1e-12?0:target==Space::hsv?d/hi:d/(1-std::abs(2*v-1));
    return {target,hue(h),sat,v,alpha};
}
Color mix(Color a,Color b,double t,Space s,HuePath path,bool premul){
    need(std::isfinite(t)&&t>=0&&t<=1,"interpolation_t_out_of_range");a=convert(a,s);b=convert(b,s);
    const auto alpha=a.alpha+(b.alpha-a.alpha)*t;
    int polar=s==Space::oklch?2:(s==Space::hsv||s==Space::hsl)?0:-1;
    double av[3]={a.x,a.y,a.z},bv[3]={b.x,b.y,b.z},v[3];
    bool powerless=false;
    if(polar>=0){bool aa=a.y<1e-7,bb=b.y<1e-7;if(s==Space::hsv){aa|=a.z<1e-12;bb|=b.z<1e-12;}if(s==Space::hsl){aa|=a.z<1e-12||a.z>1-1e-12;bb|=b.z<1e-12||b.z>1-1e-12;}powerless=aa||bb;if(aa)av[polar]=bv[polar];if(bb)bv[polar]=av[polar];}
    for(int i=0;i<3;++i)if(i==polar)v[i]=powerless?hue(av[i]):interpolateHue(av[i],bv[i],t,path);else if(premul)v[i]=alpha>0?(av[i]*a.alpha*(1-t)+bv[i]*b.alpha*t)/alpha:0;else v[i]=av[i]+(bv[i]-av[i])*t;
    Color out{s,v[0],v[1],v[2],alpha};validate(out);return out;
}
Color clamp(Color c){need(c.space==Space::linear||c.space==Space::srgb,"clamp_requires_rgb");validate(c);c.x=std::clamp(c.x,0.,1.);c.y=std::clamp(c.y,0.,1.);c.z=std::clamp(c.z,0.,1.);return c;}
Color premultiply(Color c){c=convert(c,Space::linear);c.x*=c.alpha;c.y*=c.alpha;c.z*=c.alpha;c.premultiplied=true;return c;}
Color unpremultiply(Color c){validate(c);need(c.premultiplied,"color_is_not_premultiplied");if(c.alpha>0){c.x/=c.alpha;c.y/=c.alpha;c.z/=c.alpha;}else c.x=c.y=c.z=0;c.premultiplied=false;validate(c);return c;}
ColorLinear toLinear(ColorSRGB c){auto v=convert({Space::srgb,c.x,c.y,c.z,c.alpha},Space::linear);return {v.x,v.y,v.z,v.alpha};}
ColorSRGB toSRGB(ColorLinear c){auto v=convert({Space::linear,c.x,c.y,c.z,c.alpha},Space::srgb);return {v.x,v.y,v.z,v.alpha};}
Color temperature(ColorTemperature value){
    double t=value.kelvin;need(std::isfinite(t)&&t>=1000&&t<=15000,"temperature_range_1000_15000_K");
    double u=(.860117757+1.54118254e-4*t+1.28641212e-7*t*t)/(1+8.42420235e-4*t+7.08145163e-7*t*t);
    double v=(.317398726+4.22806245e-5*t+4.20481691e-8*t*t)/(1-2.89741816e-5*t+1.61456053e-7*t*t);
    double den=2*u-8*v+4,x=3*u/den,y=2*v/den,X=x/y,Z=(1-x-y)/y;
    Color out{Space::linear,3.2409699419*X-1.5373831776-.4986107603*Z,-.9692436363*X+1.8759675015+.0415550574*Z,.0556300797*X-.2039769589+1.0569715142*Z,1};
    out.x=std::max(0.,out.x);out.y=std::max(0.,out.y);out.z=std::max(0.,out.z);
    double max=std::max({out.x,out.y,out.z});out.x/=max;out.y/=max;out.z/=max;return out;
}
Gradient::Gradient(std::vector<Stop> stops,Space s,HuePath h,bool p):stops_(std::move(stops)),space_(s),hue_(h),premultiply_(p){
    need(!stops_.empty()&&stops_.size()<=1024,"gradient_stop_limit_1_1024");name(s);
    for(const auto&v:stops_){need(std::isfinite(v.position)&&v.position>=0&&v.position<=1,"invalid_stop_position");convert(v.color,s);}
    std::stable_sort(stops_.begin(),stops_.end(),[](const Stop&a,const Stop&b){return a.position<b.position;});
}
Color Gradient::sample(double t)const{
    need(std::isfinite(t),"nonfinite_sample");auto it=std::upper_bound(stops_.begin(),stops_.end(),t,[](double t,const Stop&s){return t<s.position;});
    if(it==stops_.begin())return convert(it->color,space_);if(it==stops_.end())return convert(stops_.back().color,space_);
    auto before=it-1;return mix(before->color,it->color,(t-before->position)/(it->position-before->position),space_,hue_,premultiply_);
}
Animation::Animation(Gradient g,double d,bool l,bool p):gradient_(std::move(g)),duration_(d),loop_(l),pingPong_(p){need(std::isfinite(d)&&d>0&&d<=1e9,"invalid_animation_duration");}
Color Animation::sample(double t)const{need(std::isfinite(t)&&t>=0,"invalid_elapsed_time");double f=t/duration_;if(loop_)f=std::fmod(f,pingPong_?2.:1.);else f=std::min(f,pingPong_?2.:1.);if(pingPong_&&f>1)f=2-f;return gradient_.sample(f);}
}
