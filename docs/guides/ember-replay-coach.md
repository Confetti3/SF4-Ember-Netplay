---
name: ember-replay-coach
description: Coach an Ultra Street Fighter IV player from their SF4 Ember replays (.emberreplay, .emberpack, .usf4replay, or a zip of Ember's replays folder). Runs the script below on the files and answers in chat with a few habits the player may not know they have, why they matter, and one thing to practise for each. Use when someone shares SF4 or SF4 Ember replays and asks for tips, a review, or help with a matchup.
---

# Ember replay coach

Reads a player's SF4 Ember replays and answers in the chat: the few habits that matter most, the game knowledge behind each, and one thing to practise. It needs a chat that can run Python on uploaded files (ChatGPT with code, Claude with code tools, a local agent). Without that the replays can't be read: say so and stop.

## For players

1. In SF4 Ember open **Replays** and choose **Open the replay folder** (or go to `%APPDATA%\sf4e\replays`).
2. Zip the whole `replays` folder (right-click, **Send to > Compressed (zipped) folder**). The zip carries the hidden `.names` folder, which tells the coach which side is you. A few single `.emberreplay` files also work if you say which character you played.
3. Upload this file and the zip, and ask, for example: *"My Ember name is player1. Help me against Yang."*

## For the agent

1. Save the code block at the end of this file as `ember_coach.py`, exactly as written (Python 3.8+, standard library only).
2. Run it on everything the player uploaded:
   ```
   python3 ember_coach.py <files, folders or zips> [--me NAME | --fighter FIGHTER] [--opponent FIGHTER]
   ```
   - `--me` is their Ember name. `--fighter` is the character they played, for files without names. If the script says it can't tell which side is the player, ask which character they played and run again.
   - `--opponent` when they ask about one matchup. Leave it out for a general review; the output then lists their hardest matchups, and you can offer a matchup look next.
3. Reply in chat using the shape below. The script prints the record, up to four findings strongest first and at most one thing that works, each already written as what keeps happening, what you might not know, and what to try.

## The reply

Keep it short enough to read between games.

```
**<name> vs <opponent>: <won>–<lost> over <n> games** (one line of context, e.g. deciding rounds)

**1. <finding title>**
<What keeps happening, one or two sentences with the key number.>
*You might not know:* <the rule or idea behind it, one or two sentences.>
*Try:* <one drill.>

**2. …** (three findings at most)

**Keep doing:** <the strength, one line, if the script found one.>

Rewatch: <one or two lost deciding rounds, by file name.>
```

Rules:
- **Three findings at most.** Pick the strongest; if two describe one pattern (say, early air attacks and crouch-guarding them), merge them into one.
- **The knowledge gap is the point.** "You held down-back on 22% of his air attacks" is a number; "air attacks must be guarded standing in SF4" is what they take away.
- **Say what was pressed, never what happened.** Replays hold inputs only: no hits, damage, life, meter or positions. Write "you pressed", "he jumped", never "landed" or "punished".
- **Don't invent game specifics.** No frame data, punishes or character tricks you aren't sure of. If one would help, suggest checking it in training mode ("test whether his dive kick is punishable on block").
- **Small samples are leads.** Under about 5 games, or a finding built on few events, say so.
- No tables of statistics, no headers beyond the ones above, no charts or files unless asked. Offer to go deeper on one finding at the end, in one line.

## What the numbers mean

A replay is both players' buttons and directions on every frame, the fighters, and who won each round. Facing isn't recorded, so the script estimates it from moves that only read one way round; forward and back can be off after a cross-up. "Answered" means the first thing pressed within 40 frames (⅔ second). Treat every number as "what was pressed".

## The script

```python
#!/usr/bin/env python3
"""ember_coach.py: find gameplay trends and blind spots in Ultra Street Fighter IV
replays recorded by SF4 Ember, from the inputs alone.

  python3 ember_coach.py <files, folders or .zip> [--me NAME | --fighter FIGHTER]
                         [--opponent FIGHTER]

Reads .emberreplay, .emberpack, .usf4replay and Ember's .names notes. Standard
library only. Prints the record and the findings, strongest first: each with
what keeps happening, what the player might not know, and one thing to practise.
"""
import argparse, bisect, collections, datetime, hashlib, io, json, os, re, struct, sys, zipfile

FIGHTERS = ["Ryu", "Ken", "Chun-Li", "E. Honda", "Blanka", "Zangief", "Guile", "Dhalsim", "Balrog", "Vega", "Sagat",
            "M. Bison", "C. Viper", "Rufus", "El Fuerte", "Abel", "Seth", "Akuma", "Gouken", "T. Hawk", "Cammy", "Fei Long",
            "Dee Jay", "Sakura", "Rose", "Gen", "Dan", "Guy", "Cody", "Ibuki", "Makoto", "Dudley", "Adon", "Hakan", "Juri",
            "Yun", "Yang", "Evil Ryu", "Oni", "Rolento", "Elena", "Poison", "Hugo", "Decapre"]

# Command moves per fighter, in the game's own input notation, numpad directions
# seen from a fighter facing right (6 = forward). P/K = any punch/kick, PPP/KKK =
# all three, LK etc. = that button. "S:" marks a Super, "U:" an Ultra.
MOVES = {
    'Ryu': '6MP Collarbone Breaker|6HP Solar Plexus Strike|236P Hadoken|623P Shoryuken|214K Tatsumaki Senpukyaku|j.214K Air Tatsumaki Senpukyaku|236236P S:Shinku Hadoken|236236PPP U:Metsu Hadoken|236236KKK U:Metsu Shoryuken',
    'Ken': '4MK Inazuma Kick|6MK Step Kick|6HK Thunder Kick|236P Hadoken|623P Shoryuken|214K Tatsumaki Senpukyaku|j.214K Airborne Tatsumaki Senpukyaku|236236P S:Shoryureppa|236236PPP U:Shinryuken|236236KKK U:Guren Senpukyaku',
    'Chun-Li': '3LK Rear Spin Kick|4MK Kintekishu|6MK Kakusenshu|3HK Kakukyakuraku|j.2MK Yosokyaku (1)|[4]6P Kikoken|63214K Hazanshu|[2]8K Spinning Bird Kick|[4]646K S:Senretsukyaku|[4]646KKK U:Hosenka|236236PPP U:Kikosho|j.3MK Tenkukyaku',
    'E. Honda': '3HK Shikofumi|[4]6P Sumo Headbutt|[2]8K Sumo Smash|63214P Oicho Throw|[4]646P S:Super Killer Head Ram|[4]646PPP U:Ultimate Killer Head Ram|6321463214PPP U:Orochi Breaker',
    'Blanka': '4MP Rock Crusher|6MP Rock Crusher Overhead|3HP Amazon River Run|[4]6P Rolling Attack|[4]6K Backstep Ball|[2]8K Vertical Roll|[4]646P S:Ground Shave Roll|[4]646PPP U:Lightning Cannonball',
    'Zangief': '3HK Long Kick|360P Spinning Piledriver|623P Banishing Flat|360K Atomic Suplex|720P S:Final Atomic Buster|720PPP U:Ultimate Atomic Buster|j.720KKK U:Siberian Blizzard',
    'Guile': '6MP Straight Chop|6HP Spinning Back Knuckle|4LK Knee Bazooka|4MK Rolling Sobat|4HK Reverse Spin Kick|3HK Guile High Kick|[4]6P Sonic Boom|[2]8K Flash Kick|[4]646PPP U:Sonic Hurricane',
    'Dhalsim': '4LP Back|4MP Back|4HP Back|4LK Back|4MK Back|4HK Back|1LP Down/Back|1MP Down/Back|1HP Down/Back|1LK Down/Back|1MK Down/Back|1HK Down/Back|j.2LK Yoga Spear|j.2HP Yoga Mummy|236P Yoga Fire|63214P Yoga Flame|63214K Yoga Blast|623KKK Yoga Teleport|236236P S:Yoga Inferno|236236PPP U:Yoga Catastrophe|j.236236KKK U:Yoga Shangri-La|j.4LP Air back|j.4LK Air back|j.4MP Air back|j.4MK Air back|j.4HP Air back|j.4HK Air back|j.2MK Yoga Spear|j.2HK Yoga Spear',
    'Balrog': '[4]6P Dash Straight|[4]6K Dash Upper|[2]8P Buffalo Headbutt|[4]646P S:Crazy Buffalo (Punch)|[4]646K S:Crazy Buffalo (Kick)|[4]646PPP U:Violent Buffalo (Punch)|[4]646KKK U:Violent Buffalo (Kick)|6321463214PPP U:Dirty Bull',
    'Vega': '3MK Piece of Mercury|3HK Cosmic Heel|[4]6P Rolling Crystal Flash|[2]8P Sky High Claw|[2]8K Flying Barcelona Attack|623P Remove Claw',
    'Sagat': '6HP Heavy Tiger Elbow|6LK Low Step Kick|6HK High Step Kick|236P High Tiger Shot|236K Low Tiger Shot|623P Tiger Uppercut|623K Tiger Knee|214214K S:Angry Charge|236236K S:Tiger Genocide|236236KKK U:Tiger Destruction|236236PPP U:Tiger Cannon',
    'M. Bison': '[4]6P Psycho Crusher|[4]6K Double Knee Press|[2]8K Head Press|[4]646K S:Knee Press Nightmare|[4]646KKK U:Nightmare Booster|[2]8P Devil Reverse',
    'C. Viper': '6MP Viper Elbow|6HK Double Kick|3HK Viper Blade|214P Thunder Knuckle|214K Burning Kick|j.214K Air Burning Kick|623P Seismic Hammer|236236K S:Emergency Combination|236236PPP U:Burst Time',
    'Rufus': '6MK Vulture Kick|3MK Glory Kick|6HP Fragrance Palm|j.3MK Falcon Kick|236K Messiah Kick|236P Galactic Tornado|623P Snake Strike|236236P S:Spectacle Romance|236236PPP U:Space Opera Symphony|214214PPP U:Big Bang Typhoon',
    'El Fuerte': '6MK Shower Kick|236P Habanero Dash|214P Habanero Back Dash|623K Guacamole Leg Throw|236236K S:El Fuerte Dynamite|236236KKK U:El Fuerte Flying Giga Buster|214214KKK U:El Fuerte Ultra Spark',
    'Abel': '6MK Forward Kick|236P Change of Direction|214K Wheel Kick|236K Marseilles Roll|623P Falling Sky|63214P Tornado Throw|236236P S:Heartless|236236PPP U:Soulless|236236KKK U:Breathless',
    'Seth': 'j.2MK Yosokyaku (1)|236P Sonic Boom|623P Shoryuken|214K Hyakuretsukyaku|214P Tanden Engine|360P Spinning Piledriver|236236P S:Tanden Storm|236236PPP U:Tanden Stream|214214PPP U:Tanden Typhoon',
    'Akuma': '6MP Zagaihasatsu|236P Gohadoken|63214P Shakunetsu Hadoken|j.236P Zanku Hadoken|623P Goshoryuken|214K Tatsumaki Zankukyaku|j.214K Air Tatsumaki Zankukyaku|623K Hyakkishu|623PPP Ashura Senku (Far)|421PPP Ashura Senku (Close)',
    'Gouken': '6MP Sakotsukudaki|236P Gohadoken|623P Senkugoshoha|214K Tatsumaki Gorasesn|j.214K Airborne Tatsumaki Gorasen|623K Hyakkishu|421P Kongoshin|236236P S:Forbidden Shoryuken|236236PPP U:Shin Shoryuken|236236KKK U:Denjin Hadoken',
    'T. Hawk': '3LP Thrust Peak|j.2MP Heavy Shoulder|j.2HP Heavy Body Press|360P Mexican Typhoon|623P Tomahawk Buster|623K Condor Spire|720P S:Double Typhoon|720PPP U:Raging Typhoon|6321463214KKK U:Raging Slash',
    'Cammy': '623K Cannon Spike|236K Spiral Arrow|63214P Quick Spin Knuckle|j.214K Cannon Strike|236236K S:Spin Drive Smasher|236236KKK U:Gyro Drive Smasher|214214PPP U:CQC (Cammy Quick Combination)',
    'Fei Long': '6MK Chokkarakusho|6HK Engekishu|236P Rekkaken|421K Shienkyaku|63214K Tenshin|236236P S:Rekkashinken|236236PPP U:Rekkashingeki|236236KKK U:Gekirinken',
    'Dee Jay': '[4]6P Air Slasher|[4]6K Double Rolling Sobat|[2]8K Jackknife Maximum|[2]8P Machinegun Upper|[4]646K S:Sobat Carnival|[4]646KKK U:Sobat Festival',
    'Sakura': '6MK Flower Kick|236P Hadoken|623P Shouoken|214K Shunpukyaku|623K Sakura Otoshi|214214K S:Haru Ichiban|214214KKK U:Haru Ranman|236236PPP U:Shinku Hadoken|236236KKK U:Shinku Tengyo Hadoken',
    'Rose': '3MK Slide|6HK Soul Piede|41236P Soul Spark|236K Soul Spiral|214P Soul Reflect|623P Soul Throw|236236P S:Aura Soul Spark|236236PPP U:Illusion Spark|214214KKK U:Soul Satellite',
    'Dan': '4HK Saikyo Kick|236P Gadoken|623P Koryuken|214K Dankukyaku|j.214K Airborne Dankukyaku|236236P S:Hissho Buraiken|236236PPP U:Shisso Buraiken|236236KKK U:Haoh Gadoken',
    'Guy': '6MP Neck Breaker|3HK Ninja Sickle|214P Hozanto|214K Bushin Senpukyaku|236P Bushin Izuna Otoshi|236K Run|j.236P Kaiten Izuna Otoshi|236236P S:Bushin Hasoken|236236KKK U:Bushin Goraisenpujin|6321463214PPP U:Bushin Muso Renge|j.2MP Elbow Drop',
    'Cody': '6MP Stomach Blow|6HK Crack Kick|4MP Jaw Crusher|6HP Hammer Hook|236P Bad Stone|214P Criminal Upper|236K Ruffian Kick|236236K S:Dead End Irony|236236PPP U:Final Destruction|214214PPP U:Last Dread Dust',
    'Ibuki': '4MP Agemen|6LK Spin Kick|4MK Reverse Spin Kick|6MK Hammer Kick|3MK Sazan|6HK Bonsho Kick|j.236P Kunai|623P Tsujigoe|41236P Neck Breaker|63214P Raida|236K Kasumi Gake|623K Kazegiri|214K Tsumuji|421K Hien|j.236236P S:Kasumi Suzaku|6321463214PPP U:Yoroitoshi|236236KKK U:Hashinsho',
    'Makoto': '6LP Toward|6MP Toward|6HP Toward|6LK Toward|6MK Toward|6HK Toward|623P Fukiage|236P Hayate|214P Oroshi|63214K Karakusa|j.214K Tsurugi|236236P S:Tanden Renki|236236PPP U:Seichusan Godanzuki|236236KKK U:Abare Tosanami',
    'Dudley': '6LP Slipping Jab|6MP Stomach Blow|6MK Kidney Blow|6HP Step Straight|6HK Dart Shot|623P Jet Upper|41236P Machine Gun Blow|63214P Cross Counter|63214K Swing Blow|41236K Duck|[2]8K Thunder Bolt|236236P S:Rocket Upper|236236KKK U:Rolling Thunder|236236PPP U:Corkscrew Blow',
    'Adon': '6MP Jaguar Crunch|421K Jaguar Kick|j.214K Air Jaguar Kick|623K Rising Jaguar|63214K Jaguar Tooth|236236P S:Jaguar Varied Assault|214214KKK U:Jaguar Revolver|236236KKK U:Jaguar Avalanche',
    'Hakan': '6LP Hakan Smash|6MP Hakan Tackle|6HP Hakan Spear|6LK Step Low|6MK Front Kick|6HK Step Knee|623K Oil Shower|236P Oil Slide|360P Oil Rocket|360K Oil Dive|236236K S:Flying Oil Spin|720PPP U:Oil Coaster',
    'Juri': '6MK Sekku|236K Fuhajin|j.214K Shikusen|214K Senpusha|214P Kasatushi|214214K S:Fuharenjin|236236PPP U:Feng Shui Engine|236236KKK U:Kaisen Dankairaku',
    'Yun': '6MK Senpukyaku|6HP Dakai|j.3LK Raigekishu|j.3MK Raigekishu|j.3HK Raigekishu|236P Zesshou Hohou|623P Tetsuzanko|214P Kobokushi (Fake)|623K Nishokyaku|63214K Zenpou Tenshin|236236P S:Genei Jin|236236PPP U:You Hou|236236KKK U:Sorai Rengeki',
    'Yang': "6MK Senpukyaku|j.3LK Raigekishu|j.3MK Raigekishu|j.3HK Raigekishu|236P Tourouzan|236K Kaihou|214P Byakko Soshoda|623K Senkyutai|63214K Zenpo Tenshin|214214P S:Sei'ei Enbu|236236PPP U:Raishin Mahhaken|236236KKK U:Tenshin Senkyutai",
    'Evil Ryu': '6MP Zugaihasatsu|6MK Senbukyaku|236P Hadoken|63214P Shakunetsu Hadoken|623P Shoryuken|214K Tatsumaki|j.214K Air Tatsumaki|41236K Ryusokyaku|236236PPP U:Metsu Hadoken|236236KKK U:Messatsu-Goshoryu',
    'Oni': '6LP Toward|6HP Toward|6LK Toward|6MK Toward|6HK Toward|4MP Ganka Uchi|236P Gohadoken|63214P Gorai Hadoken|j.214P Zanku Hadosho|623P Goshoryuken|214K Tatsumaki|j.214K Air Tatsumaki|623K Sekisei Jiraiken|41236K Rakan Dantojin|236236PPP U:Meido Gohado|236236KKK U:Meido Gohado|j.236236PPP U:Air Meido Gohado|6321463214PPP U:Tenchi Sokaigen|6MP Zugai Hasatsu',
    'Rolento': '6MK Trick Rod|623K Stinger Jump|236P Patriot Circle|214K Mekong Delta Escape|214214P S:Mine Sweeper|236236KKK U:Take No Prisoners|j.2MK Spike Rod',
    'Elena': '6MP Handstand Kick|6MK Handstand Whip|4HK Round Arch|3HK Sliding|63214P Mallet Smash|623K Scratch Wheel|421K Lynx Tail|41236K Rhino Horn|214K Spin Scythe|236236K S:Spinning Beat|236236KKK U:Brave Dance|236236PPP U:Healing',
    'Poison': '6MP Elbow Drop|236P Aeolus Edge|214P Whip of Love|623K Kissed by a Goddess|214K Love Me Tender|236236P S:Thunder Whip|236236PPP U:Love Storm|6321463214PPP U:Poison Kiss',
    'Hugo': '6HP Hammer Hook|214P Giant Palm Bomber|360P Moonsault Press|623K Shootdown Backbreaker|63214K Ultra Throw|236K Monster Lariat|360K Meat Squasher|236236P S:Hammer Mountain|720PPP U:Gigas Breaker|236236KKK U:Megaton Press|j.2HP Body Press',
    'Decapre': '3MK Fox Tail|[2]8P Psycho Sting|j.[4]6K Spiral Arrow|[4]6K Scramble (Ground)|[4]646P S:Strafe Dagger|[4]646PPP U:Psycho Stream|[4]646KKK U:DCM (Ground)',
}

# ----------------------------------------------------------------- input bits
UP, DOWN, LEFT, RIGHT = 0x1, 0x2, 0x4, 0x8
LP, MP, LK, MK, HP, HK = 0x10, 0x20, 0x40, 0x80, 0x100, 0x200
PUNCHES, KICKS = LP | MP | HP, LK | MK | HK
BUTTON_NAMES = ((LP, "LP"), (MP, "MP"), (HP, "HP"), (LK, "LK"), (MK, "MK"), (HK, "HK"))
BUTTON_BITS = dict((n, b) for b, n in BUTTON_NAMES)
MIRROR = {1: 3, 3: 1, 4: 6, 6: 4, 7: 9, 9: 7}
JUMP_START, JUMP_END = 4, 44          # airborne window after Up is pressed, in frames
ANSWER_WINDOW = (4, 40)               # frames after an opponent's jump to count an answer
SPECIAL_KINDS = ("special", "super", "ultra")
THROW_KINDS = ("throw", "crouch_tech")
SESSION_GAP_S = 20 * 60               # a longer pause between games starts a new session
MAGICS = (b"EMBRPLY1", b"EMBRPAK1", b"EMBRNAM", b"#BRP", b"PK\x03\x04")
MOST_ROUND_FRAMES = (9999 + 60) * 60   # Ember's longest timer plus intro and knockout
MOTION_WINDOWS = {3: 15, 5: 20, 6: 30, 10: 45}   # frames a motion of that many directions may take
# Specials that work as anti-airs (invincible uppercuts and the like), by their names in MOVES.
# Supers and Ultras are left out on purpose: the question is the everyday answer to a jump.
ANTI_AIR = frozenset({"Shoryuken", "Goshoryuken", "Shouoken", "Koryuken", "Flash Kick", "Tiger Uppercut", "Snake Strike",
                      "Falling Sky", "Cannon Spike", "Shienkyaku", "Jackknife Maximum", "Machinegun Upper", "Kazegiri",
                      "Fukiage", "Jet Upper", "Rising Jaguar", "Nishokyaku", "Senkyutai", "Kissed by a Goddess",
                      "Scratch Wheel", "Shootdown Backbreaker", "Tomahawk Buster", "Psycho Sting"})
Reading = collections.namedtuple("Reading", "kind name ex motion")
Press = collections.namedtuple("Press", "t kind name ex motion air pressed")

def screen_dir(v):
    x = (1 if v & RIGHT else 0) - (1 if v & LEFT else 0)
    y = (1 if v & UP else 0) - (1 if v & DOWN else 0)
    return 5 + x + 3 * y

def bits_count(v):
    return bin(v).count("1")

def button_text(bits):
    return "+".join(n for b, n in BUTTON_NAMES if bits & b)

# ------------------------------------------------------------------ the files
EXPORT_HEAD = 8 + 125 + 2

def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]

def i32(b, o):
    return struct.unpack_from("<i", b, o)[0]

def read_sources(paths):
    """(label, bytes) for every file under the paths, zips opened."""
    out = []

    def add(label, data):
        if data[:4] == b"PK\x03\x04":
            try:
                with zipfile.ZipFile(io.BytesIO(data)) as z:
                    for info in z.infolist():
                        if not info.is_dir() and info.file_size < 64 << 20:
                            add(label + "/" + info.filename, z.read(info))
            except zipfile.BadZipFile:
                pass
        else:
            out.append((label, data))

    for p in paths:
        if os.path.isdir(p):
            for root, _dirs, files in os.walk(p):
                for f in files:
                    full = os.path.join(root, f)
                    if os.path.getsize(full) < 64 << 20:
                        with open(full, "rb") as fh:
                            if fh.read(8).startswith(MAGICS):
                                fh.seek(0)
                                add(full, fh.read())
        elif os.path.isfile(p):
            with open(p, "rb") as fh:
                add(p, fh.read())
    return out

def parse_replay(data):
    """One game replay ("#BRP", optionally wrapped in an Ember export) as a dict, or None."""
    record_winner = -1
    if data[:8] == b"EMBRPLY1" and len(data) > EXPORT_HEAD:
        record_winner = data[8 + 49] if data[8 + 49] in (0, 1) else -1
        data = data[EXPORT_HEAD:]
    if len(data) < 0x320 or data[:4] != b"#BRP" or data[8:12] != b"\x01\x00\x08\x00":
        return None
    rounds = u32(data, 0x18)
    if rounds < 1 or rounds > (len(data) - 0x320) // 0x88:
        return None
    at = 0x320 + 0x88 * rounds
    total = at + sum(u32(data, 0x320 + 0x88 * r + 0x7C) for r in range(rounds))
    if total != len(data):
        return None
    setting = u32(data, 0x2E0)
    seconds = ((u32(data, 0x10) | u32(data, 0x14) << 32) - 116444736000000000) // 10000000
    game = {"body": data, "rounds_to_win": (setting + 1) // 2 if setting in (1, 3, 5, 7, 15, 99) else 0,
            "time": seconds if 946684800 <= seconds <= 4102444800 else None,   # 2000 to 2100
            "record_winner": record_winner, "fighters": [], "ultras": [], "rounds": []}
    for side in range(2):
        p = 0x20 + side * 0x150
        f = i32(data, p)
        game["fighters"].append(FIGHTERS[f] if 0 <= f < len(FIGHTERS) else None)
        game["ultras"].append({0: "U1", 1: "U2", 2: "W-Ultra"}.get(i32(data, p + 20)))
    for r in range(rounds):
        base = 0x320 + 0x88 * r
        size = u32(data, base + 0x7C)
        frames = [[], []]
        for o in range(at, at + size - 2, 3):
            rec = data[o] | data[o + 1] << 8 | data[o + 2] << 16
            if rec & 0x400000:
                n = rec & 0x3FFFFF
                if len(frames[0]) + n > MOST_ROUND_FRAMES:
                    return None
                for s in range(2):
                    frames[s].extend([frames[s][-1] if frames[s] else 0] * n)
            else:
                frames[0].append(rec & 0x7FF)
                frames[1].append((rec >> 11) & 0x7FF)
        at += size
        game["rounds"].append({"wins": [i32(data, base + 0x1C), i32(data, base + 0x58)], "frames": frames})
    if None in game["fighters"]:
        return None
    game["winner"] = match_winner(game)
    return game

def match_winner(game):
    last = game["rounds_to_win"] - 1
    if last < 0:
        return None
    w = game["rounds"][-1]["wins"]
    if w[0] == last and w[1] < last:
        return 0
    if w[1] == last and w[0] < last:
        return 1
    if w[0] == last and w[1] == last and game["record_winner"] in (0, 1):
        return game["record_winner"]
    return None

def load_games(paths):
    """Every game found, with player names where an Ember note or pack names them."""
    names, games = {}, []
    for label, data in read_sources(paths):
        if data[:7] == b"EMBRNAM" and len(data) >= 21:
            head = 37 if data[7:8] == b"2" else 21
            size, n1, n2 = u32(data, 8), u32(data, 12), u32(data, 16)
            body = data[head:head + size]
            text = data[head + size:]
            names[hashlib.sha1(body).hexdigest()] = ([text[:n1].decode("utf-8", "replace"), text[n1:n1 + n2].decode("utf-8", "replace")], bool(data[20]))
        elif data[:8] == b"EMBRPAK1" and len(data) >= 12:
            hlen = u32(data, 8)
            try:
                header = json.loads(data[12:12 + hlen].decode("utf-8"))
            except ValueError:
                header = {}
            pack_names = header.get("names") if isinstance(header.get("names"), list) and len(header.get("names")) == 2 else None
            at, i = 12 + hlen, 0
            while at + EXPORT_HEAD <= len(data):
                size = EXPORT_HEAD + u32(data, at + 8 + 9)
                game = parse_replay(data[at:at + size])
                if game:
                    game["file"], game["names"], game["spectated"] = "%s#%d" % (os.path.basename(label), i + 1), list(pack_names or ["", ""]), None
                    games.append(game)
                at, i = at + size, i + 1
        else:
            game = parse_replay(data)
            if game:
                game["file"], game["names"], game["spectated"] = os.path.basename(label), ["", ""], None
                games.append(game)
    seen, unique = set(), []
    for g in games:
        key = hashlib.sha1(g["body"]).hexdigest()
        if key in seen:
            continue
        seen.add(key)
        if key in names:
            g["names"], g["spectated"] = names[key]
        unique.append(g)
    return unique

# ------------------------------------------------------------------ the moves
class Move:
    def __init__(self, text):
        key, name = text.split(" ", 1)
        self.air = key.startswith("j.")
        key = key[2:] if self.air else key
        m = re.match(r"^(\[\d\]\d+|\d+)(PPP|KKK|LP|MP|HP|LK|MK|HK|P|K)$", key)
        self.motion, self.button = m.group(1), m.group(2)
        self.kind = "ultra" if name.startswith("U:") else "super" if name.startswith("S:") else \
            "command" if len(self.motion) == 1 else "special"
        self.name = name[2:] if name[:2] in ("U:", "S:") else name
        self.priority = (0 if self.kind in ("ultra", "super") else 1 if self.motion in ("360", "720") else 2, -len(self.motion))

MOVE_LISTS = {f: sorted((Move(t) for t in MOVES.get(f, "").split("|") if t), key=lambda m: m.priority) for f in FIGHTERS}
SECTORS = {"4": {1, 4, 7}, "6": {3, 6, 9}, "2": {1, 2, 3}, "8": {7, 8, 9}}

def subsequence(dirs, pattern):
    """Whether pattern's digits appear in order in dirs [(t, d)]; returns the time of the last one or None."""
    i, last = 0, None
    for t, d in dirs:
        if i < len(pattern) and d == int(pattern[i]):
            i, last = i + 1, t
    return last if i == len(pattern) else None

def motion_done(move, hist, t, cur):
    """hist: [(t, relative dir)] changes up to t."""
    mo = move.motion
    if move.kind == "command":
        return cur == int(mo)
    if mo in ("360", "720"):
        window = [d for tt, d in hist if tt >= t - (30 if mo == "360" else 55)]
        hit = [any(d in SECTORS[s] for d in window) for s in "4628"]
        return all(hit) and (mo == "360" or sum(1 for a, b in zip(window, window[1:]) if a != b) >= 7)
    if mo.startswith("["):
        charge, rest = SECTORS[mo[1]], mo[3:]
        held_from = None
        for i in range(len(hist) - 1, -1, -1):          # newest charge stretch that ended at most 12 frames ago
            tt, d = hist[i]
            end = hist[i + 1][0] if i + 1 < len(hist) else t
            if d in charge:
                start = tt
                while i > 0 and hist[i - 1][1] in charge:
                    i -= 1
                    start = hist[i][0]
                if end - start >= 40 and end >= t - 12:
                    held_from = end
                break
        if held_from is None:
            return False
        last = subsequence([(tt, d) for tt, d in hist if tt >= held_from - 2], rest)
        return last is not None and last >= t - 10
    window = MOTION_WINDOWS.get(len(mo), 20)
    recent = [(tt, d) for tt, d in hist if tt >= t - window]
    before = [(tt, d) for tt, d in hist if tt < t - window][-1:]
    last = subsequence(before + recent, mo)
    return last is not None and last >= t - 8

def button_ok(move, pressed):
    np, nk = bits_count(pressed & PUNCHES), bits_count(pressed & KICKS)
    b = move.button
    if b == "PPP": return np >= 3
    if b == "KKK": return nk >= 3
    if b == "P": return np >= 1 and nk == 0
    if b == "K": return nk >= 1 and np == 0
    return pressed == BUTTON_BITS[b]

def read_press(fighter, hist, t, pressed, air):
    """Name the press at t from relative history: (kind, name, ex)."""
    cur = hist[-1][1] if hist else 5
    for move in MOVE_LISTS[fighter]:
        if move.air != air or not button_ok(move, pressed):
            continue
        if motion_done(move, hist, t, cur):
            ex = move.kind == "special" and (bits_count(pressed & PUNCHES) == 2 or bits_count(pressed & KICKS) == 2)
            return Reading(move.kind, move.name, ex, move.motion)
    if not air and (pressed & (LP | LK)) == (LP | LK):
        return Reading("crouch_tech", "crouching LP+LK (crouch tech)", False, "") if cur in (1, 2, 3) else Reading("throw", "throw", False, "")
    if (pressed & (MP | MK)) == (MP | MK):
        return Reading("focus", "Focus Attack", False, "")
    stance = "j." if air else "cr." if cur in (1, 2, 3) else "st."
    return Reading("normal", stance + button_text(pressed), False, "")

# ----------------------------------------------------------------- one round
class Side:
    """One player's frames in a round: presses with their direction history, and jumps."""

    def __init__(self, frames):
        self.frames = frames
        self.changes = []     # (t, screen dir)
        self.change_times = []
        self.presses = []     # (t, pressed bits, index into changes)
        self.jumps = []       # start frames
        prev, air_until = 0, -1
        for t, v in enumerate(frames):
            d = screen_dir(v)
            if not self.changes or self.changes[-1][1] != d:
                self.changes.append((t, d))
                self.change_times.append(t)
            if v & UP and not prev & UP and t > air_until:
                self.jumps.append(t)
                air_until = t + JUMP_END
            down = v & ~prev & (PUNCHES | KICKS)
            if down:
                # buttons pressed together within two frames count as one press
                if self.presses and t - self.presses[-1][0] <= 2 and not (self.presses[-1][1] & down):
                    pt, pb, pi = self.presses[-1]
                    self.presses[-1] = (pt, pb | down, pi)
                else:
                    self.presses.append((t, down, len(self.changes)))
            prev = v

    def airborne(self, t):
        return any(j + JUMP_START <= t <= j + JUMP_END for j in self.jumps if j <= t)

    def history(self, index, t, facing_right):
        """Direction changes up to press `index` from the last 70 frames (and the one held before), seen facing the given way."""
        first = bisect.bisect_left(self.change_times, t - 70, 0, index)
        return [(tt, d if facing_right else MIRROR.get(d, d)) for tt, d in self.changes[max(0, first - 1):index]]

def facing_timeline(sides, fighters):
    """Frames at which player 1 faces right, from presses that read as a move only one way round."""
    evidence = [(0, True)]
    for s in (0, 1):
        side = sides[s]
        for t, pressed, idx in side.presses:
            air = side.airborne(t)
            reads = []
            for right in (True, False):
                r = read_press(fighters[s], side.history(idx, t, right), t, pressed, air)
                reads.append(r.kind in SPECIAL_KINDS and r.motion not in ("360", "720") and not r.motion.startswith("[2]")
                             or (r.kind == "command" and air))
            if reads[0] != reads[1]:
                p1_right = reads[0] if s == 0 else reads[1]
                evidence.append((t, p1_right))
    evidence.sort()
    cleaned = [evidence[0]]
    for i in range(1, len(evidence)):
        prev, cur = cleaned[-1], evidence[i]
        nxt = evidence[i + 1] if i + 1 < len(evidence) else None
        if nxt and cur[1] != prev[1] and nxt[1] == prev[1] and nxt[0] - prev[0] < 180:
            continue                                     # one odd read between two agreeing ones
        cleaned.append(cur)
    switches = [(0, cleaned[0][1])]
    for a, b in zip(cleaned, cleaned[1:]):
        if b[1] != switches[-1][1]:
            switches.append(((a[0] + b[0]) // 2, b[1]))
    return switches, len(evidence) - 1

def p1_faces_right(switches, t):
    state = switches[0][1]
    for at, right in switches:
        if at > t:
            break
        state = right
    return state

def analyse_round(rnd, fighters):
    """Events of both players in a round, named with the estimated facing."""
    sides = [Side(rnd["frames"][0]), Side(rnd["frames"][1])]
    switches, evidence = facing_timeline(sides, fighters)

    def faces_right(s, t):
        r = p1_faces_right(switches, t)
        return r if s == 0 else not r

    events = [[], []]
    for s in (0, 1):
        side = sides[s]
        for t, pressed, idx in side.presses:
            air = side.airborne(t)
            r = read_press(fighters[s], side.history(idx, t, faces_right(s, t)), t, pressed, air)
            events[s].append(Press(t, r.kind, r.name, r.ex, r.motion, air, pressed))
    return sides, events, faces_right, evidence

def held_rel(side, t, right):
    d = screen_dir(side.frames[t]) if t < len(side.frames) else 5
    return d if right else MIRROR.get(d, d)

def jump_direction(side, j, right):
    """forward, up or back, read a few frames in, when the jump's direction is settled."""
    t = j + 3 if j + 3 < len(side.frames) and side.frames[j + 3] & UP else j
    return {9: "forward", 7: "back"}.get(held_rel(side, t, right), "up")

def is_anti_air(e):
    return e.kind == "special" and e.name in ANTI_AIR


# -------------------------------------------------------------- one matchup
def round_outcomes(game, k):
    """(won, deciding) for each round, from my side k's view; won is None when unknown."""
    out, rounds = [], game["rounds"]
    for i, rnd in enumerate(rounds):
        w = rnd["wins"]
        deciding = game["rounds_to_win"] > 1 and w[0] == w[1] == game["rounds_to_win"] - 1
        if i + 1 < len(rounds):
            nxt = rounds[i + 1]["wins"]
            mine, theirs = nxt[k] > w[k], nxt[1 - k] > w[1 - k]
            won = True if mine and not theirs else False if theirs and not mine else None
        else:
            won = None if game["winner"] is None else game["winner"] == k
        out.append((won, deciding))
    return out

def first_after(events, start, end):
    for e in events:
        if start <= e.t <= end:
            return e
        if e.t > end:
            break
    return None

class RoundView:
    """A round seen from my side: both players' frames and named presses, and who faces which way."""

    def __init__(self, rnd, fighters, k):
        sides, events, self.faces_right, self.evidence = analyse_round(rnd, fighters)
        self.k, self.o = k, 1 - k
        self.me, self.opp = sides[k], sides[1 - k]
        self.ev_me, self.ev_opp = events[k], events[1 - k]
        self.n = len(self.me.frames)

    def my_held(self, t):
        return held_rel(self.me, t, self.faces_right(self.k, t))

    def guard(self, start, end):
        """What I mostly held from start to end: stand_guard, crouch_guard or other."""
        held = [self.my_held(t) for t in range(start, min(self.n, end))]
        return "stand_guard" if held.count(4) > len(held) / 2 else "crouch_guard" if held.count(1) > len(held) / 2 else "other"

def count_presses(v, C, L):
    C["me_down_frames"] = sum(1 for x in v.me.frames if x & DOWN)
    C["opp_down_frames"] = sum(1 for x in v.opp.frames if x & DOWN)
    for who, evs, side in (("me", v.ev_me, v.me), ("opp", v.ev_opp, v.opp)):
        C[who + "_jumps"] += len(side.jumps)
        for e in evs:
            if e.kind in SPECIAL_KINDS:
                C[who + "_specials"] += 1
                C[who + "_anti_airs"] += is_anti_air(e)
            elif e.kind in ("throw", "crouch_tech", "focus"):
                C[who + "_" + e.kind] += 1

def answers_to_their_jumps(v, C, L):
    """For each forward or straight-up jump of theirs, the first thing I did."""
    lo, hi = ANSWER_WINDOW
    for j in v.opp.jumps:
        d = jump_direction(v.opp, j, v.faces_right(v.o, j))
        C["opp_jump_" + d] += 1
        if d == "back":
            continue
        e = first_after(v.ev_me, j + lo, j + hi)
        my_jump = next((t for t in v.me.jumps if j + lo <= t <= j + hi), None)
        if my_jump is not None and (e is None or my_jump < e.t):
            cat = "jumped"
        elif e is None:
            cat = "nothing"
        elif is_anti_air(e):
            cat = "anti_air"
        elif e.kind in SPECIAL_KINDS:
            cat = "other_special"
        else:
            cat = "light_normal" if e.pressed & (LP | LK) and not e.pressed & (MP | MK | HP | HK) else "normal"
        if e is not None and cat not in ("jumped", "nothing"):
            L["answer_names"].append(e.name)
        C["answer:" + cat] += 1
        C["jumps_at_me"] += 1

def their_air_attacks(v, C, L):
    """The first attack of each jump of theirs: when it came, how I guarded, what they pressed on landing."""
    for e in v.ev_opp:
        if not e.air:
            continue
        j = max((t for t in v.opp.jumps if t <= e.t), default=None)
        if j is None or any(x.air and j <= x.t < e.t for x in v.ev_opp):
            continue
        C["opp_air_attacks"] += 1
        L["air_timing"].append(e.t - j)
        if e.kind in ("special", "command"):
            L["air_moves"].append(e.name)
        pressed = first_after(v.ev_me, e.t - 3, e.t + 10)
        C["air_guard:" + ("pressed" if pressed else v.guard(e.t + 1, e.t + 13))] += 1
        nxt = first_after([x for x in v.ev_opp if x.kind != "crouch_tech"], e.t + 8, e.t + 45)  # a crouch tech is defence, not a follow-up
        L["after_air"].append(nxt.name if nxt and not nxt.air else "nothing")

def their_throws(v, C, L):
    """Their LP+LK on the ground, unless it was a tech of my throw, and whether I teched."""
    for e in v.ev_opp:
        if e.kind != "throw" or v.me.airborne(e.t):
            continue
        if any(x.kind in THROW_KINDS and e.t - 15 <= x.t < e.t - 2 for x in v.ev_me):
            continue
        C["opp_throws"] += 1
        near = [x for x in v.ev_me if e.t - 2 <= x.t <= e.t + 10]
        C["tech:" + ("teched" if any(x.kind in THROW_KINDS for x in near) else "pressed_other" if near else "nothing")] += 1

def answers_to_my_jumps(v, C, L):
    lo, hi = ANSWER_WINDOW
    for j in v.me.jumps:
        if jump_direction(v.me, j, v.faces_right(v.k, j)) == "back":
            continue
        C["my_jumps_in"] += 1
        e = first_after(v.ev_opp, j + lo, j + hi)
        C["their_answer:" + ("nothing" if e is None else "anti_air" if is_anti_air(e) else "air" if e.air else "button")] += 1

def after_my_specials(v, C, L):
    """What they did within 45 frames of each of my ground specials."""
    for e in v.ev_me:
        if e.kind != "special" or e.air:
            continue
        jump = next((t for t in v.opp.jumps if e.t < t <= e.t + 45), None)
        x = first_after(v.ev_opp, e.t + 1, e.t + 45)
        if jump is not None and (x is None or jump <= x.t):
            r = "jumped"
        elif x is None:
            r = "nothing"
        else:
            r = "focus" if x.kind == "focus" else "special" if x.kind in SPECIAL_KINDS else "button"
        L["after_my"].append((e.name, r))

ROUND_STUDIES = (count_presses, answers_to_their_jumps, their_air_attacks, their_throws, answers_to_my_jumps, after_my_specials)

def study(games, me_side):
    """Every round of the games, counted into groups: all, won, lost, deciding, round:N, fighter:X."""
    groups = collections.defaultdict(collections.Counter)
    lists = collections.defaultdict(list)
    for g in games:
        k = me_side[id(g)]
        for i, ((won, deciding), rnd) in enumerate(zip(round_outcomes(g, k), g["rounds"])):
            v = RoundView(rnd, g["fighters"], k)
            C = collections.Counter(frames=v.n, rounds=1)
            for count in ROUND_STUDIES:
                count(v, C, lists)
            if won is not None:
                C["rounds_won"] += won
            outcome = "deciding" if deciding else "won" if won else "lost" if won is False else "unknown"
            for tag in ("all", outcome, "round:%d" % (i + 1), "fighter:" + g["fighters"][k]):
                groups[tag].update(C)
    return groups, lists

# ------------------------------------------------------------------- trends
def session_trends(games, me_side):
    """Results over time: game position in a session, after a win or a loss, character switches."""
    played = sorted((g for g in games if g["time"] and g["winner"] is not None), key=lambda g: g["time"])
    out = collections.Counter()
    prev = None
    for g in played:
        k = me_side[id(g)]
        won = g["winner"] == k
        if prev is None or g["time"] - prev["time"] > SESSION_GAP_S:
            pos = 0
        else:
            pos = prev["pos"] + 1
            after = "win" if prev["won"] else "loss"
            out["after_%s_games" % after] += 1
            out["after_%s_wins" % after] += won
            out["switch_after_%s" % after] += g["fighters"][k] != prev["fighter"]
        stage = "early" if pos < 5 else "late"
        out[stage + "_games"] += 1
        out[stage + "_wins"] += won
        prev = {"time": g["time"], "won": won, "fighter": g["fighters"][k], "pos": pos}
    return out

# ----------------------------------------------------------------- findings
def pct(a, b):
    return round(100.0 * a / b) if b else 0

def per_min(C, key):
    return round(C[key] * 3600.0 / C["frames"], 1) if C["frames"] else 0.0

class Facts:
    """Everything a finding rule reads, and how to name the opponent in a sentence."""

    def __init__(self, groups, lists, trends, opponent):
        self.A, self.W, self.D = groups["all"], groups["won"], groups["deciding"]
        self.groups, self.lists, self.trends, self.opponent = groups, lists, trends, opponent
        self.they = opponent or "your opponents"
        self.They = self.they[0].upper() + self.they[1:]

KIND_LABEL = {"gap": "blind spot", "trend": "trend", "strength": "works"}
DRILL_LABEL = {"gap": "Try in training", "trend": "Try this", "strength": "Try this"}
MOST_FINDINGS = 4  # blind spots and trends shown; one strength comes after them

def finding(kind, score, title, facts, why, drill):
    return {"kind": kind, "score": score, "title": title, "facts": facts, "why": why, "try": drill}

def rule_anti_air(f):
    A, n = f.A, f.A["jumps_at_me"]
    up, none, light = A["answer:anti_air"], A["answer:nothing"], A["answer:light_normal"]
    if n < 15 or pct(up, n) >= 15 or pct(none + light, n) < 45:
        return None
    top = collections.Counter(f.lists["answer_names"]).most_common(1)
    return finding("gap", pct(none + light, n) + 20, "Jumps at you mostly go unanswered",
                   "%s jumped at you %d times. You did nothing on %d (%d%%), pressed a light button on %d, and used an anti-air special on %d.%s"
                   % (f.They, n, none, pct(none, n), light, up, " Your most common answer was %s." % top[0][0] if top else ""),
                   "Every jump needs an answer, and the answer is your character's anti-air: an invincible special such as a Shoryuken or Flash Kick, or a normal that hits upward. Light buttons usually lose to a jump-in, and doing nothing gives them a free combo or a mix-up on landing.",
                   "Record the dummy jumping in from different distances. Anti-air 8 of 10, then add straight-up jumps so you learn which ones to leave alone.")

def rule_crouch_guard_air(f):
    A, n = f.A, f.A["opp_air_attacks"]
    crouched = A["air_guard:crouch_guard"]
    if n < 15 or pct(crouched, n) < 12:
        return None
    return finding("gap", pct(crouched, n) * 2 + 10, "Crouch-guarding attacks from the air",
                   "On %d of %d attacks from the air (%d%%) you were holding down-back. You stand-guarded %d. You held down for %d%% of all play, %s %d%%."
                   % (crouched, n, pct(crouched, n), A["air_guard:stand_guard"], pct(A["me_down_frames"], A["frames"]), f.they, pct(A["opp_down_frames"], A["frames"])),
                   "In Street Fighter IV anything that hits from the air has to be guarded standing. Holding down-back while they're airborne gets you hit even though you're 'blocking'. Stand while they're in the air, then crouch for the low that follows.",
                   "Record a jump-in followed by a low. Guard high, then low, 10 times in a row.")

def rule_throw_tech(f):
    A, n = f.A, f.A["opp_throws"]
    if n < 8 or pct(A["tech:teched"], n) >= 35:
        return None
    return finding("gap", 70 - pct(A["tech:teched"], n), "Throws aren't being teched",
                   "%s put in a throw (LP+LK) %d times on the ground; you put in a tech within the next 10 frames %d times (%d%%). You used crouch tech %d times in total."
                   % (f.They, n, A["tech:teched"], pct(A["tech:teched"], n), A["me_crouch_tech"]),
                   "Pressing LP+LK just after they grab you breaks the throw. When you're guarding up close, crouching LP+LK is the standard habit: it techs a throw if one comes and gives you a crouching light attack if not.",
                   "Record a short string followed by either a throw or another jab. Answer with crouching LP+LK on the last beat.")

def rule_early_air(f):
    n = f.A["opp_air_attacks"]
    early = sum(1 for x in f.lists["air_timing"] if x < 18)
    if n < 15 or pct(early, n) < 50:
        return None
    moves = collections.Counter(f.lists["air_moves"]).most_common(1)
    return finding("gap", pct(early, n) - 15, "Their air attacks come early",
                   "%d%% of the air attacks by %s came in the first 18 frames of the jump (under a third of a second)%s."
                   % (pct(early, n), f.they, ", mostly " + moves[0][0] if moves else ""),
                   "An attack thrown right off the ground (an 'instant' air attack) arrives low and fast, so an anti-air timed for a normal jump-in comes out too late. Answer the jump as it starts, or step back so the attack lands short and punish the landing.",
                   "Record the dummy jumping and attacking as early as it can. Practise anti-airing on the jump's first frames, then practise walking back and punishing.")

def rule_followup(f):
    n = f.A["opp_air_attacks"]
    pressed = [(x, c) for x, c in collections.Counter(f.lists["after_air"]).most_common() if x != "nothing"]
    if n < 15 or not pressed or pct(pressed[0][1], n) < 30:
        return None
    top, cnt = pressed[0]
    return finding("gap", pct(cnt, n) + 10, "They do the same thing after landing",
                   "After an attack from the air, the next attack %s pressed was %s on %d of %d jumps (%d%%)." % (f.they, top, cnt, n, pct(cnt, n)),
                   "When an opponent repeats a sequence you can plan for its second half: guard the low before it comes, or beat it with something faster. Knowing what comes next is most of defence.",
                   "Record their jump-in followed by %s. Guard it every time, then find a button or move that beats it." % top)

def rule_my_jumps(f):
    A, n = f.A, f.A["my_jumps_in"]
    answered = n - A["their_answer:nothing"]
    if n < 15 or pct(answered, n) < 65:
        return None
    return finding("gap", pct(answered, n) - 20, "Your jumps get answered",
                   "You jumped forward or straight up %d times; %s answered %d (%d%%) within ⅔ second: %d with a button, %d in the air, %d with an anti-air special."
                   % (n, f.they, answered, pct(answered, n), A["their_answer:button"], A["their_answer:air"], A["their_answer:anti_air"]),
                   "A jump can't be changed once you leave the ground, so it's the easiest move in the game to punish. Players who expect it wait for it.",
                   "Jump only when they've committed: after a slow move, a projectile you saw early, or a knockdown. Count your jumps in one set and aim for half.")

def rule_deciding(f):
    W, D = f.W, f.D
    if D["rounds"] < 3 or pct(D["rounds_won"], D["rounds"]) > 35 or not W["frames"]:
        return None
    shifts = ["%s went from %.1f to %.1f a minute" % (label, per_min(W, key), per_min(D, key))
              for key, label in (("me_anti_airs", "your anti-air specials"), ("me_jumps", "your jumps"), ("opp_jumps", "their jumps"), ("opp_throws", "their throws"))
              if per_min(D, key) >= 1.4 * per_min(W, key) and per_min(D, key) - per_min(W, key) >= 0.5]
    if not shifts:
        return None
    by_round = ", ".join("%d of %d %s" % (G["rounds_won"], G["rounds"], label)
                         for label, G in (("first rounds", f.groups["round:1"]), ("second rounds", f.groups["round:2"])) if G["rounds"])
    return finding("trend", 60, "Deciding rounds change how you play",
                   "You won %s, but %d of %d deciding rounds. Compared with rounds you won: %s." % (by_round, D["rounds_won"], D["rounds"], "; ".join(shifts)),
                   "Close rounds are where players fall back on habits they'd never pick calmly: reversal guesses, extra jumps. Opponents know this and push harder there.",
                   "Rewatch your lost deciding rounds and note the first thing you change. Next time it's 1–1, play that round like round 1.")

def rule_tilt(f):
    t = f.trends
    if t["after_loss_games"] < 10 or t["after_win_games"] < 10:
        return None
    a, b = pct(t["after_loss_wins"], t["after_loss_games"]), pct(t["after_win_wins"], t["after_win_games"])
    if b - a < 15:
        return None
    return finding("trend", b - a, "A loss tends to lead to another",
                   "Across all your games: after a win you won %d%% of the next games; after a loss, %d%%." % (b, a),
                   "Losses carry over: you play the next game trying to get even instead of playing the opponent in front of you.",
                   "After a loss, take ten seconds and pick one thing to change for the next game.")

def rule_strength(f):
    """My most used ground special, when they rarely jump right after it."""
    used = collections.Counter(name for name, _r in f.lists["after_my"])
    jumped = collections.Counter(name for name, r in f.lists["after_my"] if r == "jumped")
    for name, total in used.most_common(1):
        if total >= 20 and pct(jumped[name], total) <= 20:
            return finding("strength", 0, "%s works" % name,
                           "You used %s %d times; %s jumped right after only %d (%d%%)." % (name, total, f.they, jumped[name], pct(jumped[name], total)),
                           "A move the opponent doesn't punish is a tool to build your game around.",
                           "Keep it. Walk forward behind it so they have to deal with you as well.")
    return None

RULES = (rule_anti_air, rule_crouch_guard_air, rule_throw_tech, rule_early_air, rule_followup, rule_my_jumps, rule_deciding, rule_tilt, rule_strength)

def build_findings(groups, lists, trends, opponent):
    """The strongest blind spots and trends, then at most one thing that works."""
    f = Facts(groups, lists, trends, opponent)
    found = sorted((x for x in (rule(f) for rule in RULES) if x), key=lambda x: -x["score"])
    return [x for x in found if x["kind"] != "strength"][:MOST_FINDINGS] + [x for x in found if x["kind"] == "strength"]

# ------------------------------------------------------------------ the run
def choose_me(games, me_name, fighter):
    """My side in each game, by name or fighter; guessed when neither is given."""
    note = ""
    if not me_name and not fighter:
        named = collections.Counter(n for g in games if g["spectated"] is not True for n in g["names"] if n)
        if named and sum(1 for g in games if any(g["names"])) * 2 >= len(games):
            me_name = named.most_common(1)[0][0]
            note = "Assumed you are %s, the most common player name." % me_name
        else:
            counts = collections.Counter(f for g in games for f in set(g["fighters"]))
            sys.exit("These replays carry no player names, so I can't tell which side is you. Run again with --fighter "
                     "(the character you played) or --me (your Ember name; names come from Ember's hidden .names folder, so zip the whole replays folder). Fighters in these files: "
                     + ", ".join("%s (%d games)" % fc for fc in counts.most_common()))
    sides = {}
    for g in games:
        if me_name:
            low = [n.lower() for n in g["names"]]
            if me_name.lower() in low and g["spectated"] is not True:
                sides[id(g)] = low.index(me_name.lower())
        elif fighter and g["fighters"].count(fighter) == 1:
            sides[id(g)] = g["fighters"].index(fighter)
    if fighter and not me_name and any(g["fighters"].count(fighter) == 2 for g in games):
        note = (note + " " if note else "") + "Mirror matches (%s against %s) were left out: without names the sides can't be told apart." % (fighter, fighter)
    return sides, me_name, fighter, note

def when(g):
    return datetime.datetime.fromtimestamp(g["time"], datetime.timezone.utc).strftime("%Y-%m-%d %H:%M UTC") if g["time"] else "?"

def record_lines(chosen, sides, opponent, who, D):
    """The record: overall, by my fighter, and my hardest matchups when no opponent was picked."""
    def score(key_of):
        c = collections.Counter((key_of(g), g["winner"] == sides[id(g)]) for g in chosen if g["winner"] is not None)
        return c, sorted({k for k, _ in c}, key=lambda k: -(c[(k, True)] + c[(k, False)]))
    won = sum(1 for g in chosen if g["winner"] == sides[id(g)])
    lost = sum(1 for g in chosen if g["winner"] not in (None, sides[id(g)]))
    head = "%s%s: %d game%s, won %d, lost %d." % (who, " vs " + opponent if opponent else "", len(chosen), "" if len(chosen) == 1 else "s", won, lost)
    if D["rounds"]:
        head += " Deciding rounds: won %d of %d." % (D["rounds_won"], D["rounds"])
    mine, order = score(lambda g: g["fighters"][sides[id(g)]])
    out = [head, "Your characters: " + ", ".join("%s %d–%d" % (k, mine[(k, True)], mine[(k, False)]) for k in order[:6])]
    if not opponent:
        mu, names = score(lambda g: g["fighters"][1 - sides[id(g)]])
        worst = sorted(names, key=lambda k: (mu[(k, True)] + 1) / (mu[(k, True)] + mu[(k, False)] + 2))
        hardest = ["%s %d–%d" % (k, mu[(k, True)], mu[(k, False)]) for k in worst[:3] if mu[(k, False)] >= 2]
        if hardest:
            out.append("Hardest matchups: " + ", ".join(hardest))
    if len(chosen) < 5:
        out.append("Small sample: under 5 games. Treat every finding as a lead to test, not a fact.")
    return out

def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="+")
    ap.add_argument("--me", help="your Ember player name")
    ap.add_argument("--fighter", help="your fighter; used only when the files carry no names or --me is not given")
    ap.add_argument("--opponent", help="only games against this fighter")
    a = ap.parse_args(argv)
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(errors="replace")
    fix = {f.lower(): f for f in FIGHTERS}
    for attr in ("fighter", "opponent"):
        v = getattr(a, attr)
        if v and v.lower() not in fix:
            sys.exit("Unknown fighter %r. Known: %s" % (v, ", ".join(FIGHTERS)))
        setattr(a, attr, fix[v.lower()] if v else None)
    games = load_games(a.paths)
    if not games:
        sys.exit("No SF4 replays found in those files.")
    sides, me_name, fighter, note = choose_me(games, a.me, a.fighter)
    mine = [g for g in games if id(g) in sides]
    if not mine:
        sys.exit("None of the %d games has you in it. Give --me NAME or --fighter FIGHTER." % len(games))
    chosen = [g for g in mine if not a.opponent or g["fighters"][1 - sides[id(g)]] == a.opponent]
    if not chosen:
        sys.exit("No games against %s." % a.opponent)
    groups, lists = study(chosen, sides)
    findings = build_findings(groups, lists, session_trends(mine, sides), a.opponent)
    lines = record_lines(chosen, sides, a.opponent, me_name or fighter, groups["deciding"])
    if note:
        lines.append("Note: " + note)
    lines.append("")
    lines.append("Findings, strongest first:" if findings else "No clear pattern passed the thresholds; the sample may be too small or too even.")
    for i, x in enumerate(findings, 1):
        lines += ["", "%d. %s (%s)" % (i, x["title"], KIND_LABEL[x["kind"]]),
                  "   What keeps happening: " + x["facts"], "   What you might not know: " + x["why"], "   %s: %s" % (DRILL_LABEL[x["kind"]], x["try"])]
    lost = [g for g in sorted(chosen, key=lambda g: g["time"] or 0)
            if g["winner"] not in (None, sides[id(g)]) and any(d for _w, d in round_outcomes(g, sides[id(g)]))]
    if lost:
        lines += ["", "Lost deciding rounds to rewatch: " + ", ".join("%s (%s)" % (g["file"], when(g)) for g in lost[-3:])]
    print("\n".join(lines))


if __name__ == "__main__":
    main()
```
