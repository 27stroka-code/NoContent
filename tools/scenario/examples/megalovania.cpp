#include "nc_scenario.h"

namespace {
constexpr double pi = 3.141592653589793;
constexpr int sampleRate = 24000;
constexpr int bpm = 120;
constexpr double sixteenth = 60.0 / (4*bpm);
constexpr int stepFrames = int(sixteenth * sampleRate);
constexpr int attack = sampleRate * 6 / 1000;
constexpr int release = sampleRate * 30 / 1000;

struct Note { int pitch, start; double duration, amplitude; };
// Four bars beginning on D5, C5, B4 and A#4. Offsets and lengths are sixteenths.
constexpr Note score[] = {
    {74,  0,1,.92}, {74,  1,1,.81}, {86,  2,1.5,.91}, {81,  4,1,.86}, {80,  7,1,.83},
    {79,  9,1,.89}, {77, 11,2,.88}, {74, 13,1,.80}, {77, 14,1,.81}, {79, 15,1,.87},
    {72, 16,1,.92}, {72, 17,1,.81}, {86, 18,1.5,.91}, {81, 20,1,.86}, {80, 23,1,.83},
    {79, 25,1,.89}, {77, 27,2,.88}, {74, 29,1,.80}, {77, 30,1,.81}, {79, 31,1,.87},
    {71, 32,1,.92}, {71, 33,1,.81}, {86, 34,1.5,.91}, {81, 36,1,.86}, {80, 39,1,.83},
    {79, 41,1,.89}, {77, 43,2,.88}, {74, 45,1,.80}, {77, 46,1,.81}, {79, 47,1,.87},
    {70, 48,1,.92}, {70, 49,1,.81}, {86, 50,1.5,.91}, {81, 52,1,.86}, {80, 55,1,.83},
    {79, 57,1,.89}, {77, 59,2,.88}, {74, 61,1,.80}, {77, 62,1,.81}, {79, 63,1,.87},
};

constexpr int notes = sizeof(score)/sizeof(score[0]);
constexpr int scoreSteps() {
    double last=0;
    for (const auto& n:score)
        if (n.start+n.duration>last) last=n.start+n.duration;
    const int whole=static_cast<int>(last);
    return whole+(last>whole);
}
constexpr int limitPitch(bool high) {
    int limit=score[0].pitch;
    for (const auto& n:score)
        if (high?n.pitch>limit:n.pitch<limit) limit=n.pitch;
    return limit;
}
constexpr int steps = scoreSteps(), lowest=limitPitch(false)-1, highest=limitPitch(true)+1;
constexpr int frameCount = steps * stepFrames;
constexpr int maxRectangles = 96;
constexpr int beatSteps = 4;
constexpr int timeTickCount = steps/beatSteps+1;
constexpr int pitchTickCount = highest-lowest+1;
static_assert(3+timeTickCount+pitchTickCount+notes<=maxRectangles,
              "Too many notes or axis ticks for the 96-rectangle panel.");
static_assert(frameCount <= sampleRate*8, "The SDK supports a clip of up to eight seconds.");

struct MusicSequencer {
    int noteAt(double time) const {
        const double step=time/sixteenth;
        for(int i=0;i<notes;++i)
            if (step>=score[i].start && step<score[i].start+score[i].duration) return i;
        return -1;
    }
};

double frequency(int midi) {
    // 440 * 2^((midi - 69) / 12), using the equal-tempered semitone ratio.
    constexpr double semitone = 1.0594630943592952646;
    double hz=440;
    for (int n=69;n<midi;++n) hz*=semitone;
    for (int n=69;n>midi;--n) hz/=semitone;
    return hz;
}

constexpr unsigned phaseIndexBits = 7;
constexpr unsigned waveformSize = 1u << phaseIndexBits;
constexpr unsigned fractionBits = 32-phaseIndexBits;
constexpr unsigned fractionMask = (1u << fractionBits)-1;
constexpr double phaseScale = 4294967296.0;
static_assert(sizeof(unsigned)==4, "The oscillator expects a 32-bit phase accumulator.");

struct Waveform { double values[waveformSize+1]{}; };

constexpr double cosine(double angle) {
    double value=1, term=1;
    for (int order=2; order<=16; order+=2) {
        term*=(-angle*angle)/(order*(order-1));
        value+=term;
    }
    return value;
}

constexpr Waveform waveform(bool pulse) {
    Waveform wave{};
    for (unsigned i=0;i<=waveformSize;++i) {
        // Two lead cycles and one triangle cycle share one period. Precompute
        // their 8-bit blend so the per-sample loop only interpolates a table.
        const auto leadIndex=(i*2)%waveformSize;
        const int centered=leadIndex<=waveformSize/2 ?
            static_cast<int>(leadIndex) : static_cast<int>(leadIndex)-static_cast<int>(waveformSize);
        const double c=cosine(2*pi*centered/waveformSize);
        const double second=2*c*c-1, third=c*(4*c*c-3);
        const double lead=pulse?(c+.34*second+.125*third)/1.465:c;
        const double position=double(i)/waveformSize;
        const double sub=position<.5?4*position-1:3-4*position;
        const double value=.80*lead+.20*sub;
        wave.values[i]=static_cast<int>(value*127+(value>=0?.5:-.5))/127.0;
    }
    return wave;
}

constexpr Waveform pulseWave=waveform(true);
constexpr Waveform sineWave=waveform(false);

float samples[frameCount]{};

class AudioSynthesizer {
public:
    bool ready() const { return cursor==frameCount; }

    void generate(const MusicSequencer& sequencer) {
        // Render bounded blocks outside the mixer thread. Load oscillator state
        // once per note segment to keep each WASM step inside its fuel budget.
        const int limit=cursor+512<frameCount?cursor+512:frameCount;
        while (cursor<limit) {
            if (cursor==nextEvent) beginEvent(sequencer);
            const int end=limit<nextEvent?limit:nextEvent;
            if (current>=0) renderFrames(end);
            cursor=end;
        }
    }

    bool play(nc::Handle entity) const { return nc::play_pcm(entity,sampleRate,samples,frameCount)!=0; }

private:
    void beginEvent(const MusicSequencer& sequencer) {
        current=sequencer.noteAt(double(cursor)/sampleRate);
        if (current<0) {
            nextEvent=frameCount;
            for (const auto& note:score)
                if (note.start*stepFrames>cursor && note.start*stepFrames<nextEvent)
                    nextEvent=note.start*stepFrames;
            return;
        }
        const auto& note=score[current];
        start=cursor;
        nextEvent=cursor+static_cast<int>(note.duration*stepFrames+.5);
        const auto hz=frequency(note.pitch);
        phase=0;
        phaseStep=static_cast<unsigned>(hz*phaseScale/(sampleRate*2.0)+.5);
        wave=hz*3<.45*sampleRate?&pulseWave:&sineWave;
        const double soften=note.pitch>79?.76:.94;
        gain=hz<.45*sampleRate?.235*note.amplitude*soften:0;
    }

    void renderFrames(int end) {
        if (gain==0) return;
        const auto& shape=*wave;
        const double level=gain;
        const int first=start, last=nextEvent-1;
        const unsigned step=phaseStep;
        unsigned position=phase;
        for (int frame=cursor;frame<end;++frame) {
            const unsigned whole=position>>fractionBits;
            const double fraction=(position&fractionMask)*(1.0/(1u<<fractionBits));
            const double tone=shape.values[whole]+(shape.values[whole+1]-shape.values[whole])*fraction;
            const int age=frame-first, remaining=last-frame;
            double envelope=1;
            if (age<attack) envelope=age*(1./attack);
            if (remaining<release && remaining*(1./release)<envelope) envelope=remaining*(1./release);
            samples[frame]=float(level*tone*envelope);
            position+=step;
        }
        phase=position;
    }

    int cursor=0, current=-1, nextEvent=0, start=0;
    const Waveform* wave=&pulseWave;
    unsigned phase=0, phaseStep=0;
    double gain=0;
};

constexpr float left=-1.70f, right=1.75f, bottom=-.77f, top=.80f;
constexpr double duration=steps*sixteenth;
constexpr float timeScale=(right-left)/duration;
constexpr float pitchScale=(top-bottom)/(highest-lowest);
constexpr unsigned background=0x101010, axes=0xffffff, trace=0xe94704;
constexpr unsigned activeTrace=0xff7c0f, playhead=0x939393, playheadGrip=0xf4daba;

// Affine map from seconds and MIDI pitches to the plane on the entity.
float x(double time) { return left+float(time*timeScale); }
float y(int pitch) { return bottom+(pitch-lowest)*pitchScale; }

nc::PanelRect segment(const Note& note,unsigned tint) {
    // The pitch is constant on [start, start + duration). Rests have no segment.
    const auto pitch=y(note.pitch);
    return {x(note.start*sixteenth),pitch-.012f,
            x((note.start+note.duration)*sixteenth),pitch+.012f,tint};
}

struct GraphRenderer {
    void build(nc::Handle panel) {
        nc::PanelRect rects[maxRectangles]{};
        int count=0;
        rects[count++]={-1.92f,-.97f,1.92f,.97f,background};

        constexpr float axisWidth=.006f;
        rects[count++]={left-axisWidth,bottom-axisWidth,right+.065f,bottom+axisWidth,axes};
        rects[count++]={left-axisWidth,bottom-axisWidth,left+axisWidth,top+.065f,axes};

        for (int step=0;step<=steps;step+=beatSteps) {
            const float position=x(step*sixteenth);
            const float length=step%16==0?.054f:.030f;
            rects[count++]={position-.004f,bottom-length,position+.004f,bottom,axes};
        }
        for (int pitch=lowest;pitch<=highest;++pitch) {
            const float position=y(pitch);
            const float length=pitch%12==0?.052f:.027f;
            rects[count++]={left-length,position-.0035f,left,position+.0035f,axes};
        }

        for (const auto& note:score) rects[count++]=segment(note,trace);
        nc::panel(panel,0,rects,count);
    }

    void render(nc::Handle panel,double time,int note) {
        const bool playing=time>=0;
        const float position=x(!playing?0:time>duration?duration:time);
        if (position==lastX && note==lastNote && playing==wasPlaying) return;
        lastX=position;
        lastNote=note;
        wasPlaying=playing;

        nc::PanelRect overlay[3];
        int count=0;
        overlay[count++]={position-.018f,bottom-.089f,position+.018f,bottom-.055f,playheadGrip};
        if (playing)
            overlay[count++]={position-.004f,bottom,position+.004f,top,playhead};
        if (note>=0)
            overlay[count++]=segment(score[note],activeTrace);
        nc::panel(panel,1,overlay,count);
    }

    float lastX=10;
    int lastNote=-2;
    bool wasPlaying=false;
};

nc::Handle createEntity() {
    using nc::Axis;
    double fx=nc::look(Axis::x), fz=nc::look(Axis::z);
    const double length2=fx*fx+fz*fz;
    if (length2<.04) { fx=0; fz=-1; }
    else { const auto k=1/__builtin_sqrt(length2); fx*=k; fz*=k; }
    auto entity=nc::spawn("terminal.music_panel",
        nc::player(Axis::x)+fx*3.1,nc::player(Axis::y)+1.35,nc::player(Axis::z)+fz*3.1);
    if (entity) nc::face(entity,-fx,-fz);
    return entity;
}
}

extern "C" void nc_fixed_update(double) {
    static MusicSequencer sequencer;
    static AudioSynthesizer synth;
    static GraphRenderer graph;
    static nc::Handle entity=0;
    static bool initialized=false, playing=false;
    if (!synth.ready()) {
        synth.generate(sequencer);
        return;
    }
    if (!initialized) {
        entity=createEntity();
        initialized=true;
        if (!entity) return;
        graph.build(entity);
        graph.render(entity,-1,-1);
        return;
    }
    if (!nc::exists(entity)) return;

    if (nc::clicked(entity)%2) {
        if (playing) {
            nc::pcm_stop(entity);
            playing=false;
        } else if (synth.play(entity)) {
            playing=true;
            return;
        }
    }
    const double position=playing?nc::pcm_position(entity):-1;
    if (position<0) playing=false;
    graph.render(entity,position,sequencer.noteAt(position));
}
