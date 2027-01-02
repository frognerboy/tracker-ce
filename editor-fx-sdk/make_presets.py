#!/usr/bin/env python3
"""Writes the presets of the effects as .ptp files, from the table below.

    python3 editor-fx-sdk/make_presets.py [sd-card/System/Effects/Presets]

The names of the knobs and their ranges come from the sources of the effects. Knobs that are not named
keep their default. The Tracker puts the tempo of the project in the place of BPM, and keeps the text of
effects that speak. The first preset is the one that an effect opens with at first, so it is a mild one.
"""
import re
import struct
import sys
from pathlib import Path

SDK = Path(__file__).resolve().parent

PRESETS = {
    "echo_machine": {
        "1 Tape Eighth": dict(Style="Tape", Sync="1/8.", Fdbk=45, Mix=30),
        "2 Studio Slap": dict(Style="Studio", Sync="Time", Time=90, Fdbk=8, Mix=28, Drive=10, Wobble=0),
        "3 Rockabilly Slap": dict(Style="Tape", Sync="Time", Time=130, Fdbk=12, Mix=35, Drive=45, Wobble=20),
        "4 Dub Siren": dict(Style="Worn Tape", Sync="1/4.", Fdbk=82, Mix=45, Drive=55, Wobble=45, LowCut=180, HighCut=3500),
        "5 Ping-Pong 16ths": dict(Style="Analog", Sync="1/16.", Fdbk=50, Mix=32, Mode="PingPong"),
        "6 Dark Analog": dict(Style="Analog", Sync="1/4", Fdbk=55, Mix=22, Drive=15, HighCut=2500),
        "7 Wide Diffuse": dict(Style="Diffuse", Sync="1/4.", Fdbk=65, Mix=40, Mode="Wide", LowCut=150, HighCut=6000),
        "8 Telephone": dict(Style="Phone", Sync="1/8", Fdbk=55, Mix=40),
        "9 Tight Double": dict(Style="Studio", Sync="Time", Time=30, Fdbk=0, Mix=40, Mode="Wide", Drive=0, Wobble=35, Tail="Cut Off"),
        "Runaway": dict(Style="Worn Tape", Sync="1/8", Fdbk=104, Mix=50, Drive=70, Wobble=60, LowCut=120, HighCut=5000),
    },
    "micro_shift": {
        "1 Tight": dict(Style="Tight", Mix=40),
        "2 Barely There": dict(Style="Tight", Detune=60, Delay=70, Mix=25, Warmth=0),
        "3 Slow Chorus": dict(Style="Moving", Mix=50),
        "4 Wide Synth": dict(Style="Wide", Mix=60, Focus=200),
        "5 Firm Bass": dict(Style="Tight", Mix=50, Focus=400, Warmth=30),
        "6 Mono to Stereo": dict(Style="Wide", Mix=70, Source="Mono"),
        "7 Seasick": dict(Style="Moving", Detune=200, Delay=160, Mix=80, Warmth=35),
    },
    "multimode_filter": {
        "1 Warm Top Off": dict(Mode="LPF 12dB", Cutoff=6040, Reso=0, Drive="SoftSat"),
        "2 Deep Low-Pass": dict(Mode="LPF 24dB", Cutoff=640, Reso=25),
        "3 Acid": dict(Mode="LPF 24dB", Cutoff=840, Reso=70, Drive="SoftSat"),
        "4 Sub Only": dict(Mode="LPF 24dB", Cutoff=140, Reso=0),
        "5 Clear the Lows": dict(Mode="HPF 12dB", Cutoff=190, Reso=0),
        "6 Thin Hats": dict(Mode="HPF 12dB", Cutoff=5040, Reso=35),
        "7 Radio": dict(Mode="BPF 12dB", Cutoff=1640, Reso=45, Drive="HardClip"),
        "8 Hollow": dict(Mode="Notch", Cutoff=740, Reso=10),
        "9 Folded": dict(Mode="LPF 24dB", Cutoff=2040, Reso=40, Drive="Foldback"),
    },
    "robot_voice": {
        "1 Machine": dict(Note="C", Octave=2, Step="1/8"),
        "2 Man Machine Low": dict(Note="A", Octave=1, Step="1/8", Wave="Thick", Formant=-2, Smooth=35),
        "3 Choir of Robots": dict(Note="D", Octave=2, Step="1/4", Chord="Minor", Wave="Thick", Smooth=60),
        "4 Major Chord": dict(Note="C", Octave=2, Step="1/4", Chord="Major", Smooth=60),
        "5 Short Pulse": dict(Note="C", Octave=2, Step="1/16", Gate=55, Wave="Pulse", Smooth=15),
        "6 Small Robot": dict(Note="C", Octave=3, Step="1/8", Wave="Square", Formant=6),
        "7 Giant": dict(Note="E", Octave=1, Step="1/4", Wave="Thick", Formant=-7, Hiss=35),
        "8 Cheap Toy": dict(Note="G", Octave=2, Step="1/8", Wave="Square", Bands="8", Hiss=75, Smooth=10),
        "9 Motor": dict(Note="C", Octave=-1, Step="1/4", Wave="Pulse", Smooth=20),
    },
    "tape_machine": {
        "1 Gentle 15 ips": dict(Drive=35, Speed="15 ips"),
        "2 Clean 30 ips": dict(Drive=25, Speed="30 ips"),
        "3 Hot Drums": dict(Drive=70, Speed="15 ips", Output=-2),
        "4 Warm and Dark": dict(Drive=50, Speed="7.5 ips", Tone=-25, Bias=25),
        "5 Cassette": dict(Drive=50, Speed="Cassette", Wobble=35, Hiss=25),
        "6 Chewed Cassette": dict(Drive=65, Speed="Cassette", Tone=-20, Wobble=80, Hiss=45),
        "7 Crushed Parallel": dict(Drive=95, Speed="15 ips", Mix=45, Output=-2),
        "8 Gritty Low Bias": dict(Drive=55, Speed="7.5 ips", Bias=-60, Tone=10, Output=-1),
    },
    "transient_shaper": {
        "1 A Little Punch": dict(Attack=3, Sustain=0),
        "2 Hard Knock": dict(Attack=5.5, Sustain=-5),
        "3 Tight and Dry": dict(Attack=0, Sustain=-9),
        "4 More Room": dict(Attack=-1.5, Sustain=5),
        "5 Soft Front": dict(Attack=-8, Sustain=0),
        "6 Pad from a Hit": dict(Attack=-12, Sustain=4.5),
    },
    "vinyl_record": {
        "1 Clean 45": dict(Speed="45 Single", Record="Vinyl", Needle="Studio", Warp=10, Crackle=8, Surface=12, Rumble=5, Drive=20),
        "2 Dusty LP": dict(Speed="33 LP", Record="Vinyl", Needle="Home", Inside=40, Warp=30, Crackle=45, Surface=35, Rumble=20),
        "3 Club Dubplate": dict(Speed="45 Single", Record="Lacquer", Needle="Club", Inside=10, Warp=8, Crackle=5, Surface=8, Rumble=20, Drive=45),
        "4 Worn Breaks": dict(Speed="45 Single", Record="Worn", Needle="Club", Inside=60, Warp=35, Crackle=60, Surface=45, Drive=45),
        "5 Warped LP": dict(Speed="33 LP", Record="Vinyl", Needle="Home", Warp=90, Crackle=35),
        "6 Shellac 78": dict(Speed="78", Record="Shellac", Needle="Crystal", Warp=35, Crackle=65, Surface=60, Width=0),
        "7 Spin Up": dict(Speed="45 Single", Record="Vinyl", Needle="Club", Warp=10, Crackle=15, Surface=12, SpinUp=800),
        "8 Only the Wow": dict(Speed="33 LP", Record="Lacquer", Needle="Studio", Inside=0, Warp=55, Crackle=0, Surface=0, Rumble=0, Drive=0, Width=100),
    },
    "analog_kick_gen": {
        "1 Round": dict(TopFreq=140, SubFreq=48, Decay=350, Click=0.4),
        "2 Short House": dict(TopFreq=180, SubFreq=52, Decay=240, Click=0.7),
        "3 Techno": dict(TopFreq=230, SubFreq=46, Decay=420, Click=0.85),
        "4 Long Sub": dict(TopFreq=110, SubFreq=40, Decay=900, Click=0.15),
        "5 Soft": dict(TopFreq=90, SubFreq=50, Decay=280, Click=0),
        "6 Tom": dict(TopFreq=170, SubFreq=80, Decay=300, Click=0.2),
    },
    "chiptune_gen": {
        "1 Kick": dict(Voice="Kick", Note=48, Decay=250),
        "2 Snare": dict(Voice="Snare", Note=60, Decay=180),
        "3 Closed Hat": dict(Voice="HiHat", Note=72, Decay=50),
        "4 Open Hat": dict(Voice="HiHat", Note=72, Decay=350),
        "5 Triangle Bass": dict(Voice="Triangle", Note=36, Decay=400),
        "6 Minor Arp": dict(Voice="Pulse25", Note=60, Arp="Minor", Speed=50, Decay=500),
        "7 Major Arp": dict(Voice="Pulse12", Note=60, Arp="Major", Speed=50, Decay=500),
        "8 Laser": dict(Voice="Pulse50", Note=84, Decay=300, Sweep=-24),
        "9 Coin": dict(Voice="Pulse50", Note=76, Arp="Octave", Speed=15, Decay=350),
        "One Square Cycle": dict(Voice="Pulse50", Note=60, Length="SingleCyc"),
        "One Triangle Cycle": dict(Voice="Triangle", Note=60, Length="SingleCyc"),
    },
    "speech_gen": {
        "1 Clear Man": dict(Voice="Male", Mode="Natural", Pitch=110, Speed=150),
        "2 Clear Woman": dict(Voice="Female", Mode="Natural", Pitch=205, Speed=150),
        "3 Old Computer": dict(Voice="Male", Mode="Robot", Pitch=100, Speed=130, Grime="Amiga 8b"),
        "4 Whisper": dict(Voice="Female", Mode="Whisper", Speed=120),
        "5 Giant": dict(Voice="Male", Mode="Natural", Pitch=65, Speed=95, Mouth=80, Throat=70),
        "6 Elf": dict(Voice="Female", Mode="Natural", Pitch=320, Speed=190, Mouth=130, Throat=150),
        "7 Broken Toy": dict(Voice="Female", Mode="Robot", Pitch=240, Speed=170, Throat=130, Grime="Lo-Fi"),
    },
    "wave_maker": {
        "1 Sine to Saw": dict(Start="Sine", End="Saw"),
        "2 Saw to Square": dict(Start="Saw", End="Square"),
        "3 Closing Filter": dict(Start="Saw", End="Saw", BrightA=64, BrightB=1, Curve=-40),
        "4 Resonant Sweep": dict(Start="Saw", End="Saw", BrightA=4, BrightB=48, PeakA=3, PeakB=40, PeakAmt=70),
        "5 Vocal A I O": dict(Start="Vocal A", Middle="Vocal I", End="Vocal O"),
        "6 Vocal U E A": dict(Start="Vocal U", Middle="Vocal E", End="Vocal A"),
        "7 Glass": dict(Start="Sine", Middle="Bell", End="Organ", Drift=15),
        "8 Hollow Reed": {"Start": "Square", "End": "Pulse", "Odd-Evn": -60, "BrightA": 20, "BrightB": 40},
        "9 Old Digital": dict(Start="Pulse", Middle="Vocal E", End="Bell", Drift=35, Grit="8 bit"),
        "Organ Drawbars": dict(Start="Sine", Middle="Organ", End="Bell", BrightA=16, BrightB=32),
    },
}

PARAM = re.compile(
    r'PTFX_PARAM_(\w+)\s*\(\s*"([^"]*)"\s*,\s*(.*?)\)\s*,?\s*(?://.*)?$|^\s*\{\s*"([^"]+)",(.*)PARAM_(?:INT|FLOAT)', re.M)


def read_knobs(effect):
    """(name, kind, smallest, largest, default, options) for each knob"""
    source = (SDK / "effects" / (effect + ".c")).read_text()
    shapes = re.search(r'#define SHAPES ("[^"]*")', source)
    if shapes:
        source = source.replace("SHAPES", shapes.group(1), 1).replace("SHAPES", shapes.group(1))
        source = source.replace('" "', "")
    table = source[source.index("PLUGIN_PARAMS["):]
    table = table[: table.index("};")]
    number = lambda text: float(text.strip().rstrip("f"))
    knobs = []
    for kind, name, rest, name2, rest2 in PARAM.findall(table):
        if name2:
            kind, name, rest = "INT", name2, rest2
        if kind == "LIST":
            default, options = rest.split(",", 1)
            options = options.strip().strip('"').split("|")
            knobs.append((name, kind, 0, len(options) - 1, float(default), options))
        elif kind in ("INT", "FLOAT"):
            low, high, default = [number(part) for part in rest.split(",")[:3]]
            knobs.append((name, kind, low, high, default, None))
        else:
            knobs.append((name, kind, 0, 1, 0.0, None))
    return re.search(r"PTFX_NAME:\s*(.+)", source).group(1).strip(), knobs


def make(effect, values):
    _, knobs = read_knobs(effect)
    unknown = set(values) - {knob[0] for knob in knobs}
    assert not unknown, f"{effect}: no knob {unknown}"
    numbers = []
    for name, _, low, high, default, options in knobs:
        value = values.get(name, default)
        value = float(options.index(value)) if isinstance(value, str) else float(value)
        assert low <= value <= high, f"{effect}: {name} = {value}"
        numbers.append(value)
    numbers += [0.0] * (12 - len(numbers))
    return struct.pack("<4sH42sBB2x12f", b"PTFP", 1, (effect + ".ptfx").encode(), len(knobs), 0, *numbers)


def main():
    root = Path(sys.argv[1]) if len(sys.argv) > 1 else SDK.parent / "sd-card/System/Effects/Presets"
    for effect, presets in PRESETS.items():
        folder = root / read_knobs(effect)[0]
        folder.mkdir(parents=True, exist_ok=True)
        for name, values in presets.items():
            (folder / (name + ".ptp")).write_bytes(make(effect, values))
        print(f"{folder.name}: {len(presets)}")


if __name__ == "__main__":
    main()
