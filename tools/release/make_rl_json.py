#!/usr/bin/env python3
"""Writes recomplauncher.json (RecompLauncher: setup, settings, saves, achievements; docs/DEVELOPERS.md in its repository) and checks it against the game's own code.

    python3 tools/release/make_rl_json.py             writes recomplauncher.json
    python3 tools/release/make_rl_json.py --check     only checks: every key exists with those values, the defaults are the game's, every achievement's event is fired

An achievement's number never changes and is never used again: players' unlocks are stored by it.
"""
import json
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
S = []


def add(id_, label, help_, group, **more):
    S.append({"id": id_, "label": label, "help": help_, "group": group, **more})


def choice(key, label, help_, group, names, values=None, when=None, advanced=False):
    values = values if values is not None else range(len(names))
    m = {"choices": [{"label": n, "set": {key: str(v)}} for n, v in zip(names, values)], "defaults": {}}
    if when:
        m["when"] = when
    if advanced:
        m["advanced"] = True
    add(key, label, help_, group, **m)


def toggle(key, label, help_, group, when=None, advanced=False):
    choice(key, label, help_, group, ["Off", "On"], None, when, advanced)


def slider(key, label, help_, group, lo, hi, step, when=None, advanced=False):
    m = {"slider": {"key": key, "min": lo, "max": hi, "step": step, "format": "%.0f"}, "defaults": {}}
    if when:
        m["when"] = when
    if advanced:
        m["advanced"] = True
    add(key, label, help_, group, **m)


# ---------------------------------------------------------------- the settings, as on the game's own pages
G = "Display"
choice("resolution", "Resolution", "How finely the game is drawn. Automatic matches your window or screen.", G, ["Automatic", "1280 x 720", "1920 x 1080", "2560 x 1440", "3840 x 2160 (4K)"])
S.append({"id": "display_mode", "label": "Display Mode", "help": "Big Picture mode always starts in fullscreen.", "group": G, "choices": [
    {"label": "Window", "set": {"fullscreen": "0"}}, {"label": "Fullscreen", "set": {"fullscreen": "1", "fs_exclusive": "0"}}, {"label": "Exclusive Fullscreen", "set": {"fullscreen": "1", "fs_exclusive": "1"}}], "defaults": {}})
choice("window_size", "Window Size", "The size of the window when the game is not in fullscreen.", G, ["1280 x 720", "1600 x 900", "1920 x 1080", "2560 x 1440"], when={"fullscreen": "0"})
toggle("vsync", "VSync", "Avoids tearing. Off gives the lowest input lag.", G)
choice("fps_limit", "Frame Rate Limit", "60 is what the game was made for. More is experimental: smoother, but some animations may not look right yet.", G,
       ["30", "60", "120 (Experimental)", "144 (Experimental)", "Match My Display (Experimental)", "Unlimited (Experimental)"], [30, 60, 120, 144, -1, 0])
choice("sim_timing", "Game Timing", "Real-Time keeps the game's speed the same at any frame rate. Classic follows the frame rate, as on the PS2.", G, ["Classic", "Real-Time"], advanced=True)
choice("frameskip", "Frame Skip", "Automatic skips drawing a frame only when the PC falls behind.", G, ["Off", "Automatic", "Draw 1 of 2", "Draw 1 of 3", "Draw 1 of 4"], advanced=True)
toggle("draw_thread", "Graphics Thread", "Draws on a processor core of its own, for a steadier frame rate.", G, advanced=True)
choice("show_fps", "FPS Counter", "The frame rate in a corner of the picture.", G, ["Off", "Simple", "Detailed"], advanced=True)
choice("fps_corner", "Counter Position", "The corner the FPS counter sits in.", G, ["Top Left", "Top Right", "Bottom Left", "Bottom Right"], advanced=True)
toggle("pause_unfocused", "Pause in the Background", "Pauses the game while you are in another window.", G)
choice("film_look", "Picture Look", "A color style for the ballpark. The scoreboard keeps its own colors.", G, ["Off", "Film", "Vivid", "Classic TV", "Golden Hour", "Cool", "Black and White"])
slider("film_amount", "Look Strength", "How much of the picture look is mixed in.", G, 0, 100, 5)
slider("vignette", "Vignette", "Darkens the corners, as a camera lens does.", G, 0, 100, 5, advanced=True)
slider("grain", "Film Grain", "Fine moving grain over the ballpark.", G, 0, 100, 5, advanced=True)
slider("brightness", "Brightness", "Adds or removes light evenly.", G, -50, 50, 5, advanced=True)
slider("contrast", "Contrast", "The distance between dark and bright.", G, 50, 150, 5, advanced=True)
slider("saturation", "Saturation", "How strong the colors are.", G, 0, 200, 5, advanced=True)
slider("gamma", "Gamma", "Brightens or darkens the mid-tones.", G, 50, 200, 5, advanced=True)
choice("crt", "Retro Effect", "Imitates a TV of the era.", G, ["Off", "Scanlines", "CRT Screen"])

G = "Graphics"
PRESET = ["resolution", "aa", "aniso", "sharpen", "texture_quality", "shadow_quality", "shade_quality", "field_detail", "background_blur", "round"]
PRESETS = {"Low": (1, 1, 4, 0, 1, 0, 0, 0, 0, 0), "Medium": (2, 4, 8, 0, 2, 1, 1, 1, 1, 1), "High": (0, 3, 16, 5, 2, 2, 2, 1, 1, 1), "Ultra": (4, 5, 16, 10, 3, 3, 3, 2, 1, 1), "Handheld": (1, 4, 4, 0, 1, 0, 0, 0, 0, 0)}
S.append({"id": "preset", "label": "Graphics Preset", "help": "Sets the options below in one go. Until you choose something here, the game picks what suits your graphics card.", "group": G,
          "choices": [{"label": n, "set": dict(zip(PRESET, map(str, v)))} for n, v in PRESETS.items()] + [{"label": "Custom", "set": {}}], "defaults": {}})
choice("aa", "Anti-Aliasing", "Smooths jagged edges. SMAA is light. Supersampling looks the cleanest and costs the most.", G, ["Off", "FXAA", "FXAA High Quality", "SMAA", "Supersampling", "Supersampling + SMAA"], [0, 1, 2, 4, 3, 5])
toggle("auto_quality", "Automatic Quality", "Draws the picture a little smaller when the graphics card can't keep up.", G, advanced=True)
choice("texture_quality", "Texture Quality", "The size of uniforms, logos and ballparks. Low and Medium are for cards with little memory.", G, ["Low", "Medium", "High", "Ultra"])
choice("shadow_quality", "Shadow Quality", "How fine and soft the shadows are.", G, ["Low", "Medium", "High", "Ultra"])
choice("shade_quality", "Ambient Shading", "The soft shade where things meet.", G, ["Off", "Medium", "High", "Ultra"])
choice("field_detail", "Field Detail", "Blades of grass and crumbs of dirt.", G, ["Low", "High", "Ultra"])
choice("crowd", "Crowd", "Lively fills the stands with people in the colors of the two schools.", G, ["Classic", "Lively"])
choice("aniso", "Anisotropic Filtering", "Keeps the field and signs sharp in the distance.", G, ["Off", "2x", "4x", "8x", "16x"], [0, 2, 4, 8, 16], advanced=True)
slider("sharpen", "Sharpening", "Brings out fine detail in the finished picture.", G, 0, 100, 5, advanced=True)
toggle("round", "Rounder Players", "Smooths the outlines of players, caps and gloves.", G, advanced=True)
choice("gpu_api", "Graphics API", "OpenGL has the new lighting, grass and uniforms. Vulkan is plainer, for PCs where OpenGL gives trouble.", G, ["Automatic", "OpenGL", "Vulkan"], [0, 1, 3], advanced=True)
toggle("tex_replace", "HD Textures", "The new menus, logos and graphics. Off shows the 2007 originals.", G, advanced=True)
choice("lighting", "Enhanced Lighting", "The light on the ballpark. Realistic has the natural colors of a camera at the game.", G, ["Off", "Realistic", "Broadcast", "Vivid", "Cinematic"], [0, 4, 1, 2, 3])
choice("hour", "Time of Day", "For Exhibition the Select Stadium page decides.", G, ["Day", "Evening", "Night", "Mixed"])
choice("weather", "Weather", "For Exhibition the Select Stadium page decides. Dynasty games have the weather of their region.", G, ["Clear", "Overcast", "Fog", "Rain", "Mixed"])
toggle("time_passes", "Time Passes", "An afternoon game can end under the lights.", G)
toggle("cloud_shadows", "Cloud Shadows", "Shadows of clouds drift over the field on clear days.", G, advanced=True)
slider("lamp_glow", "Tower Light Glow", "The halo around the stadium lights at night.", G, 0, 200, 10, advanced=True)
choice("background_blur", "Background Blur", "The camera focuses on the pitcher and the field, the stands go soft.", G, ["Off", "Batting", "Batting and Pitching"])
choice("bokeh", "Bokeh Size", "How far out of focus the background is.", G, ["Small", "Medium", "Large", "Extra Large"], advanced=True)

G = "Broadcast"
choice("scorebug", "Broadcast Look", "The score bug, player cards and transitions. Classic Presentation is the look of 2006 to 2010.", G, ["Modern", "Classic Presentation"])
choice("ticker", "ESPN Ticker", "Scores, standings and the count at the lower edge.", G, ["Off", "Between Innings", "Always"])
toggle("theme", "Broadcast Theme", "The theme plays before the game, between innings and after the last out.", G)
slider("theme_volume", "Theme Volume", "How loud the theme is.", G, 0, 100, 5, when={"theme": "1"})
toggle("intro_movies", "EA Sports Intro", "The short intro when the game starts. Any button skips it.", G)

G = "Camera"
choice("pitching_camera", "Pitching Camera", "Broadcast stands further back. Behind the Batter shows the pitch come in.", G, ["Original", "Broadcast", "Behind the Batter"])
choice("batting_camera", "Batting Camera", "The strike zone from close by, or the original.", G, ["Original", "Strike Zone", "Strike Zone 2"])
choice("camera_back", "Field of View", "How much of the field is on the picture, with every camera.", G, ["Original", "A Little Wider", "Wider"])

G = "Hitting"
Z = {"hit_style": "1"}
COLORS = ["White", "Yellow", "Green", "Cyan", "Blue", "Red", "Orange", "School Color", "Custom"]
choice("hit_style", "Hitting Style", "Zone (Beta): move a reticle to where the ball will cross the plate and swing in time.", G, ["Classic", "Zone (Beta)"])
toggle("swing_feedback", "Swing Feedback", "A word beside the strike zone says how your swing was.", G)
slider("strike_zone", "Strike Zone", "How solid the strike zone and the ring for your guess are. 0 hides them.", G, 0, 100, 5)
choice("skip_pitch", "Skip Between Pitches", "After a pitch, Cross goes straight to the next one.", G, ["Off", "On"])
choice("pci_mode", "Reticle Movement", "Standard springs back when you let go. Fixed stays where you leave it.", G, ["Standard", "Fixed"], when=Z)
slider("pci_sens", "Reticle Sensitivity", "Low is finer, high gets to the edge sooner.", G, 0, 100, 5, when=Z)
slider("pci_sens_x", "Horizontal Sensitivity", "Only from side to side. 50 is the same as Reticle Sensitivity.", G, 0, 100, 5, when=Z, advanced=True)
slider("pci_sens_y", "Vertical Sensitivity", "Only up and down. 50 is the same as Reticle Sensitivity.", G, 0, 100, 5, when=Z, advanced=True)
slider("pci_dead", "Stick Dead Zone", "Raise it if the reticle drifts by itself.", G, 0, 40, 1, when=Z, advanced=True)
choice("pci_curve", "Response Curve", "Smooth and Strong move less near the middle of the stick.", G, ["Linear", "Smooth", "Strong"], when=Z, advanced=True)
slider("pci_smooth", "Movement Smoothing", "Takes the shaking out of the stick.", G, 0, 100, 5, when=Z, advanced=True)
choice("pci_anchor", "Starting Point", "Where the reticle waits before the pitch.", G, ["Middle", "Up", "Down", "Inside", "Outside", "Up and In", "Up and Away", "Down and In", "Down and Away"], when=Z)
choice("pci_anchor_reset", "Your Own Point Lasts", "How long a point set with L3 stays.", G, ["One Pitch", "One Batter", "Half an Inning", "The Whole Game"], when=Z, advanced=True)
PCI_SHAPES = ["Off", "Circle", "Dashed Circle", "Side Arcs", "Segments", "Brackets", "Diamond", "Hexagon", "Crosshair", "Wings", "Bat Outline", "Baseball Seams", "Home Plate"]
S.append({"id": "pci_preset", "label": "Reticle Preset", "help": "Ready-made reticles. The three shapes below can be combined freely.", "group": G, "when": Z, "choices": [
    {"label": n, "set": dict(zip(["pci_shape_center", "pci_shape_inner", "pci_shape_outer"], map(str, v)))} for n, v in {"Classic": (1, 5, 2), "Minimal": (4, 0, 4), "Crosshair": (4, 8, 1), "Bat": (4, 10, 4),
    "Rings": (2, 1, 1), "Wings": (2, 3, 9), "Baseball": (8, 0, 2), "Diamond": (6, 6, 12)}.items()] + [{"label": "Custom", "set": {}}], "defaults": {}})
choice("pci_shape_center", "Center Shape", "Your sweet spots.", G, ["Off", "Three Diamonds", "Three Dots", "Three Lines", "Dot", "Crosshair", "Diamond", "Small Ring", "Baseball", "Bat"], when=Z)
choice("pci_shape_inner", "Inner Shape", "Where your batter hits the ball well. It counts even when it is off.", G, PCI_SHAPES, when=Z)
choice("pci_shape_outer", "Outer Shape", "How far your batter reaches. It counts even when it is off.", G, PCI_SHAPES, when=Z)
slider("pci_center_size", "Center Size", "How large the center is drawn.", G, 50, 200, 10, when=Z, advanced=True)
slider("pci_opacity", "Reticle Opacity", "How solid the reticle is.", G, 0, 100, 5, when=Z)
slider("pci_line", "Line Thickness", "How thick its lines are.", G, 50, 200, 10, when=Z, advanced=True)
slider("pci_fade", "Fade During the Pitch", "The reticle fades once the ball is on its way.", G, 0, 100, 5, when=Z, advanced=True)
for k, n in (("center", "Center"), ("inner", "Inner"), ("outer", "Outer")):
    choice("pci_color_" + k, n + " Color", "The color of this part of the reticle.", G, COLORS, when=Z, advanced=True)
for k in ("Red", "Green", "Blue"):
    slider("pci_" + k.lower(), "Custom " + k, "The %s in your own color, for parts set to Custom." % k.lower(), G, 0, 255, 5, when=Z, advanced=True)

G = "Controls"
choice("control_style", "Control Style", "The buttons on the field. The Show puts swings, throws, dives and pickoffs where MLB The Show has them.", G, ["MVP 07", "The Show"])
choice("button_icons", "Button Icons", "Automatic shows the buttons of what you touched last.", G, ["Automatic", "PlayStation", "Xbox", "Keyboard"])
choice("throwing", "Throwing", "Hold longer to throw harder.", G, ["Buttons", "Right Stick"])
choice("menu_back", "Back in the Menus", "The button that goes back in the game's menus.", G, ["Circle (B)", "Triangle (Y)"])
toggle("lower_input_delay", "Lower Input Delay", "Your buttons show up on the screen sooner. Turn it off if the game does not run evenly.", G)
choice("pad_feel", "Controller Feedback", "Full also uses what a DualSense can do.", G, ["Off", "Rumble", "Full"])
toggle("trigger_feel", "Trigger Resistance", "L2 and R2 of a DualSense get heavier while you pitch.", G, when={"pad_feel": "2"}, advanced=True)
toggle("light_bar", "Light Bar in School Colors", "On a DualSense or DualShock 4.", G, advanced=True)
BUTTONS = [("Cross", "cross"), ("Circle", "circle"), ("Square", "square"), ("Triangle", "triangle"), ("L1", "l1"), ("R1", "r1"), ("L2", "l2"), ("R2", "r2"), ("L3", "l3"), ("R3", "r3"),
           ("Up", "up"), ("Down", "down"), ("Left", "left"), ("Right", "right"), ("Start", "start"), ("Select", "select")]
STICKS = [("Left Stick Up", "lstick_up"), ("Left Stick Down", "lstick_down"), ("Left Stick Left", "lstick_left"), ("Left Stick Right", "lstick_right"),
          ("Right Stick Up", "rstick_up"), ("Right Stick Down", "rstick_down"), ("Right Stick Left", "rstick_left"), ("Right Stick Right", "rstick_right"), ("Fast Forward", "fast_forward")]
S.append({"id": "keys", "label": "Keyboard", "help": "One key for each button of the PlayStation controller.", "group": G, "advanced": True,
          "bindings": {"max": 1, "actions": [{"label": n, "key": "key_" + k} for n, k in BUTTONS + STICKS]}, "defaults": {}})
S.append({"id": "pad_buttons", "label": "Controller", "help": "Which button of your controller stands for which of the PlayStation's.", "group": G, "advanced": True,
          "bindings": {"max": 1, "actions": [{"label": n, "key": "pad_" + k, "pad": True} for n, k in BUTTONS]}, "defaults": {}})

G = "Sound"
slider("volume", "Volume", "Game, music and commentary.", G, 0, 100, 5)
choice("mute", "Sound", "Mutes the game.", G, ["On", "Muted"])
toggle("fight_songs", "Fight Songs", "The schools' fight songs play among your songs in the menus.", G)

G = "Game"
choice("division", "Division", "Which of College Baseball 27's games starts. Each has its own dynasties.", G, ["Division I", "Division II", "Division III"], [1, 2, 3])
toggle("mod_iso", "College Baseball 27", "Off plays the original game of 2007. The two have saves of their own.", G, advanced=True)

# ---------------------------------------------------------------- achievements: number, title, what to do, points, event, icon, type
A = [
    (1, "Play Ball", "Play a game to the last out", 5, "first_game", "flag", None),
    (2, "First Knock", "Get your first hit", 5, "first_hit", "star", None),
    (3, "Gone Yard", "Hit your first home run", 5, "first_home_run", "rocket", None),
    (4, "Caught Looking", "Strike out a batter", 5, "first_strikeout", "target", None),
    (5, "First W", "Win a game", 5, "first_win", "medal", "progression"),
    (6, "Road Win", "Win a game as the visiting team", 10, "road_win", "map", None),
    (7, "Back-to-Back Jacks", "Hit home runs with two batters in a row in the same inning", 10, "back_to_back", "together", None),
    (8, "Grand Slam", "Hit a home run with the bases loaded", 25, "grand_slam", "gem", None),
    (9, "Walk-Off", "Win at home with the last swing of the game", 10, "walk_off", "steps", None),
    (10, "Walk-Off Homer", "End the game with a home run", 25, "walk_off_homer", "flame", None),
    (11, "Hat Trick", "Hit three home runs in one game with the same player", 25, "three_homers", "award", None),
    (12, "5-Hit Game", "Get five hits in one game with the same player", 25, "five_hits", "done", None),
    (13, "Hit for the Cycle", "Single, double, triple and home run in one game with the same player", 50, "cycle", "endless", None),
    (14, "450-Foot Homer", "Hit a home run of 450 feet or more", 25, "homer_450", "mountain", None),
    (15, "10-Run Inning", "Score ten runs in one inning", 25, "runs_10", "bolt", None),
    (16, "Bat Around", "Send nine batters to the plate in one inning", 10, "bat_around", "dice", None),
    (17, "Strike Out the Side", "Strike out three batters in one inning", 10, "strike_out_side", "crosshair", None),
    (18, "10 Strikeouts", "Strike out ten batters in one game", 10, "strikeouts_10", "swords", None),
    (19, "20 Strikeouts", "Strike out twenty batters in one game", 50, "strikeouts_20", "sword", None),
    (20, "Complete Game", "Go the whole way of a nine-inning game with one pitcher", 25, "complete_game", "hourglass", None),
    (21, "Shutout", "Win a nine-inning game without giving up a run", 25, "shutout", "shield", None),
    (22, "No-Hitter", "Win a nine-inning game without giving up a hit", 50, "no_hitter", "ghost", None),
    (23, "Perfect Game", "Nobody reaches base in nine innings: 27 up, 27 down", 50, "perfect_game", "sparkles", None),
    (24, "Immaculate Inning", "Strike out the side on nine pitches", 50, "immaculate_inning", "magic", None),
    (25, "Turn Two", "Turn a double play", 5, "double_play", "puzzle", None),
    (26, "Triple Play", "Get three outs in one play", 50, "triple_play", "gift", None),
    (27, "Stolen Base", "Steal a base", 5, "stolen_base", "fast", None),
    (28, "Steal Home", "Steal home plate", 50, "steal_home", "secret", None),
    (29, "Down by 5", "Win after trailing by five runs or more", 25, "comeback_5", "heart", None),
    (30, "Extra Innings", "Win a game in extra innings", 10, "extra_innings", "timer", None),
    (31, "Best of the Best", "Win a game on the hardest difficulty", 25, "hardest_win", "skull", None),
    (32, "5-Game Win Streak", "Win five Dynasty games in a row that you play yourself", 25, "win_streak_5", "sun", None),
    (33, "10-Game Win Streak", "Win ten Dynasty games in a row that you play yourself", 50, "win_streak_10", "moon", None),
    (34, "Make Omaha", "Reach the College World Series in a Dynasty", 25, "make_omaha", "compass", "progression"),
    (35, "National Champions", "Win the College World Series in a Dynasty", 50, "national_champions", "trophy", "win"),
    (36, "Back-to-Back Titles", "Win the College World Series two years in a row", 50, "back_to_back_titles", "crown", None),
]


def achievements():
    out = []
    for i, title, text, points, event, icon, kind in A:
        e = {"id": i, "title": title, "description": text, "points": points}
        if kind:
            e["type"] = kind
        e["event"] = event
        e["icon"] = icon
        out.append(e)
    return out


# ---------------------------------------------------------------- the file
def build(defaults):
    for s in S:
        keys = [k for c in s.get("choices", []) for k in c["set"]] + ([s["slider"]["key"]] if "slider" in s else []) + [a["key"] for a in s.get("bindings", {}).get("actions", [])]
        s["defaults"] = {k: defaults[k] for k in dict.fromkeys(keys)}
    system = {"windows": {"version": "10", "graphics": {"opengl": "3.3"}}}
    specs = os.path.join(ROOT, "tools", "release", "system.json")      # minimum, recommended, notes: only what has been measured
    if os.path.exists(specs):
        system.update(json.load(open(specs, encoding="utf-8")))
    return {
        "$schema": "https://recomplauncher.com/schema/recomplauncher.json",
        "format": 1,
        "name": "MVP 27 College Baseball",
        "repo": "elripalda/MVP27Baseball-Recomp",
        "inputs": [{
            "id": "game", "role": "game",
            "label": "Your disc image of MVP 07 NCAA Baseball for PlayStation 2, USA, SLUS-21582 (.iso, .chd, .cso or .zso)",
            "help": "The original MVP 07 NCAA Baseball disc, not the College Baseball 27 ISO. The mod is already in the game.",
            "formats": [{"type": "file", "extensions": ["iso", "chd", "cso", "zso", "bin", "img"]}],
            "check": {"ids": ["SLUS-21582"]},
            "dumps": [{"name": "USA", "size": 4300275712, "crc32": "9a9c2fc9"}],
        }],
        "prepare": {
            "program": ["MVP27.exe"], "args": ["--prepare", "--game={input:game}"], "label": "College Baseball 27, put together with your disc",
            "done": ["{data}/mods/mvp27/pack.txt", "{data}/game/SLUS_215.82"],
        },
        "start": {"program": ["MVP27.exe"], "args": ["--game={input:game}", "--play"], "opens": "game"},
        "config": [{"id": "main", "format": "ini", "file": [{"path": "{data}/mvp07.ini"}]}],
        "saves": ["{data}/memcards/", "{data}/jukebox/"],      # always these two in this order, here and in the Android app (RecompSaveDoor in its AndroidManifest.xml): copies go back by their place in the list. The second one was the file jukebox.txt up to 0.25
        "android_saves_shared": True,
        "folders": {n: [{"path": "{data}/" + p}] for n, p in (("saves", "memcards"), ("backups", "memcards-backup"), ("mods", "mods"), ("soundtrack", "Soundtrack"), ("screenshots", "screenshots"), ("logs", "logs"))},
        "actions": [
            {"id": "soundtrack", "label": "Open Soundtrack Folder", "help": "Put a folder with your own songs in there. They play in the menus.", "open": "soundtrack"},
            {"id": "mods", "label": "Open Mods Folder", "help": "Each mod is a folder of its own.", "open": "mods"},
            {"id": "saves", "label": "Open Saves Folder", "help": "The memory card, one folder for each save.", "open": "saves"},
            {"id": "screenshots", "label": "Open Screenshots Folder", "help": "Pictures you took with F12 and Photo Mode.", "open": "screenshots"},
        ],
        "exit_codes": {
            "20": "It couldn't find your disc image. Choose it again on this page.",
            "21": "This disc image can't be used. Choose the original, unmodded MVP 07 NCAA Baseball (PS2, USA, SLUS-21582), not the College Baseball 27 ISO. The mod is already in the game.",
            "22": "There is not enough free space on this drive. The game needs about 2.5 GB more.",
            "23": "The game can't write to its own folder. Is the drive full or write-protected?",
            "24": "Files of the game are missing or damaged. Install it again.",
            "25": "The game couldn't open its window. Install the newest driver for your graphics card.",
        },
        "looks": {"graphics": "opengl", "lines": 448},
        "system": system,
        "settings": S,
        "achievements": achievements(),
    }


# ---------------------------------------------------------------- the game's code says what there is
def fields():
    s = open(os.path.join(ROOT, "runtime", "src", "settings.cpp"), encoding="utf-8").read()
    a = s.index("std::vector<Field> v = {")
    out = {}
    for k, i, b, lo, hi in re.findall(r'\{"(\w+)", (nullptr|&s\.\w+), (nullptr|&s\.\w+)(?:, (-?\d+), (-?\d+))?\}', s[a:s.index("};", a)]):
        out[k] = ((b if i == "nullptr" else i)[3:], int(lo or 0), int(hi or 1))
    names = {}
    for arr, pre in (("kKeys", "key_"), ("kPads", "pad_")):
        names[pre] = re.findall(r'"(\w+)"', s[s.index("const " + arr + "["):].split("};")[0])
    return out, names


def defaults_of(out, names):
    h = open(os.path.join(ROOT, "runtime", "include", "settings.h"), encoding="utf-8").read()
    h = h[h.index("struct Settings {"):]
    h = re.sub(r"//.*", "", h[:h.index("};\n") if "\n};\n" not in h else h.index("\n};\n")])
    val = {}
    for kind, rest in re.findall(r"\b(int|bool)\s+([^;(){}\[\]]+);", h):
        for part in rest.split(","):
            if "=" in part:
                n, v = (x.strip() for x in part.split("=", 1))
                val[n] = {"true": "1", "false": "0"}.get(v, v)
    d = {k: val[m] for k, (m, _, _) in out.items() if m in val}
    key = [int(x) for x in re.search(r"key\[BIND_COUNT\] = \{([^}]*)\}", h).group(1).split(",")]
    pad = [int(x) for x in re.search(r"pad\[BIND_PADS\] = \{([^}]*)\}", h).group(1).split(",")]
    sdl = {**{4 + i: chr(65 + i) for i in range(26)}, **{30 + i: str((i + 1) % 10) for i in range(10)}, 40: "Return", 41: "Escape", 42: "Backspace", 43: "Tab", 44: "Space", 79: "Right", 80: "Left", 81: "Down", 82: "Up", **{89 + i: "Keypad %d" % (i + 1) for i in range(9)}, 98: "Keypad 0", 225: "Left Shift", 229: "Right Shift"}
    pads = {0: "A", 1: "B", 2: "X", 3: "Y", 4: "Back", 6: "Start", 7: "LS", 8: "RS", 9: "LB", 10: "RB", 11: "D-Pad Up", 12: "D-Pad Down", 13: "D-Pad Left", 14: "D-Pad Right", 100: "LT", 101: "RT"}
    d.update({n: sdl[v] for n, v in zip(names["key_"], key)})
    d.update({n: pads[v] for n, v in zip(names["pad_"], pad)})
    return d


def check(j, out, names, d):
    bad = []
    seen = set()
    for s in j["settings"]:
        if s["id"] in seen:
            bad.append("twice: " + s["id"])
        seen.add(s["id"])
        if len(s["label"]) > 40:
            bad.append("long label: " + s["label"])
        for k, v in [(k, v) for c in s.get("choices", []) for k, v in c["set"].items()] + list(s.get("when", {}).items()):
            if k not in out:
                bad.append(f"{s['id']}: the game has no setting {k}")
            elif not out[k][1] <= int(v) <= out[k][2]:
                bad.append(f"{s['id']}: {k} = {v} is outside {out[k][1]}..{out[k][2]}")
        if "slider" in s:
            q = s["slider"]
            if q["key"] not in out or q["min"] < out[q["key"]][1] or q["max"] > out[q["key"]][2]:
                bad.append(f"{s['id']}: slider {q['key']} {q['min']}..{q['max']}")
        for a in s.get("bindings", {}).get("actions", []):
            if a["key"] not in names[a["key"][:4]]:
                bad.append("no such key: " + a["key"])
        if len(s.get("choices", [])) and s["id"] != "preset" and not any(all(d[k] == v for k, v in c["set"].items()) for c in s["choices"]):
            bad.append(f"{s['id']}: the game's default is none of the choices ({s['defaults']})")
    ev = open(os.path.join(ROOT, "runtime", "src", "game_events.cpp"), encoding="utf-8").read()
    fired = set(re.findall(r'say\("(\w+)"\)', ev))
    listed = [a["event"] for a in j["achievements"]]
    if fired != set(listed) or len(listed) != len(set(listed)):
        bad.append(f"achievements: only in the code {fired - set(listed)}, only in the list {set(listed) - fired}")
    codes = open(os.path.join(ROOT, "runtime", "include", "paths.h"), encoding="utf-8").read()
    for n, v in re.findall(r"(RL_\w+) = (\d+)", codes):
        if v not in j["exit_codes"] and n != "RL_NOT_READY":
            bad.append(f"exit code {n} ({v}) is not explained")
    left = sorted(set(out) - {k for s in j["settings"] for k in s["defaults"]} - {"version", "graphics_picked", "auto_step", "setup_done", "check_updates", "tex_dump", "gs_threads", "pci_test"})
    return bad, left


def main():
    out, names = fields()
    d = defaults_of(out, names)
    j = build(d)
    bad, left = check(j, out, names, d)
    path = os.path.join(ROOT, "recomplauncher.json")
    text = json.dumps(j, indent=2, ensure_ascii=False) + "\n"
    if "--check" in sys.argv:
        if not os.path.exists(path) or open(path, encoding="utf-8").read() != text:
            bad.append("recomplauncher.json is not what this script makes: run it once without --check")
    elif not bad:
        open(path, "w", encoding="utf-8").write(text)
    print(f"{len(j['settings'])} settings, {len(j['achievements'])} achievements, {len(text)} bytes; in the game but not on the page: {' '.join(left)}")
    for b in bad:
        print("WRONG:", b)
    sys.exit(1 if bad else 0)


main()
