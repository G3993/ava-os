"""Offline AVA director. One final request + current controls in, one proposed action out.

Run with python3 -u. Uses Cue when installed or AVA_CUE_HOME points to its
checkout. The same model and eligibility checks work with the standard library.
No audio, files from the sound library, network or persistent conversation state.
"""
import json
import os
import re
import sys

if os.environ.get("AVA_CUE_HOME"):
    sys.path.insert(0, os.path.join(os.environ["AVA_CUE_HOME"], "src"))
try:
    import cue_harness as cue
except ModuleNotFoundError as exc:
    if exc.name != "cue_harness":
        raise
    cue = None


def music_tools(surface):
    """Only offer actions AVA can currently perform. Slots count from one."""
    tools = {}

    def register(name, description, **choices):
        if all(choices.values()):
            tools[name] = (description, choices)

    if surface["free"]:
        register("instrument.add", "Add a sound in a free slot.", sound=surface["available"])
    parts = [p for p in surface["parts"] if not p["leaving"] and 1 <= p["slot"] <= 5]
    slots = [p["slot"] for p in parts]
    shaped = [p["slot"] for p in parts if p["shapes"]]
    register("instrument.weight", "Set prominence in the generated blend.",
             slot=slots, percent=range(101))
    register("instrument.when", "Set when a part plays.",
             slot=slots, mode=("always", "touch", "waves"))
    register("instrument.step", "Move one step on the sound grid.", slot=shaped,
             toward=("soft", "intense", "still", "moving", "close", "vast"))
    register("instrument.articulation", "Set how the instrument is played.", slot=shaped,
             style=("natural", "bow", "pluck", "strike", "swell", "glide"))
    register("journey.bend", "Bend the journey from here.", direction=("up", "down"))
    if surface["playing"]:
        if surface["free_loop"]:
            register("loop.grab", "Repeat the previous bars of music.", bars=(4, 8))
        register("loop.level", "Set a loop fader.", slot=surface["loops"], percent=range(101))
    return tools


def validate(tools, name, args):
    if name not in tools:
        raise ValueError("That control is unavailable right now.")
    _, choices = tools[name]
    if args.keys() != choices.keys() or any(
        type(args[k]) is not type(values[0]) or args[k] not in values
        for k, values in choices.items()
    ):
        raise ValueError("That part, shape or value is unavailable.")
    return {"tool": name, "arguments": dict(args)}


def clean(text):
    return " ".join(re.sub(r"[,.!?]+(?=\s|$)", "", text.casefold()).split())


# Default to an acoustic kit, upright bass, grand piano or warm legato cello
# when no matching part is already present. Never invent a sound outside the bank.
DEFAULT_SOUND = {
    "drums": "tight acoustic drum kit",
    "bass": "walking upright bass",
    "piano": "grand piano, romantic",
    "cello": "warm legato cello, low register",
    "low cello": "warm legato cello, low register",
    "drums with brushes": "brushed jazz drums",
    "brushed drums": "brushed jazz drums",
}


def choose(words, s):
    """A small, deliberately closed vocabulary. Do not guess at ambiguous names."""
    text = re.sub(r"^(?:please |can you |could you )", "", clean(words))
    text = re.sub(r" please$", "", text)
    numbers = {"one": 1, "two": 2, "three": 3, "four": 4, "five": 5, "eight": 8}

    def number(value):
        return numbers.get(value, int(value) if value.isdigit() else None)

    def part(query):
        query = re.sub(r"^(?:the|a|an) ", "", query)
        index = re.fullmatch(r"(?:part|instrument|slot) (\w+)", query)
        if query in ("it", "that", "this", "this instrument") or index:
            slot = number(index[1]) if index else s["selected"]
            matches = [p for p in s["parts"] if p["slot"] == slot]
        else:
            matches = [p for p in s["parts"] if query == clean(p["name"])]
            if not matches:
                matches = [p for p in s["parts"] if set(query.split()) <= set(clean(p["name"]).split())]
        if len(matches) > 1:
            raise ValueError("Which instrument? Say its slot number.")
        if matches and matches[0]["leaving"]:
            raise ValueError("That instrument is fading out.")
        return matches[0] if matches else None

    def slot(query):
        p = part(query)
        if not p:
            raise ValueError("Name a current instrument or select one.")
        return p["slot"]

    match = re.fullmatch(r"(?:loop|repeat|grab)(?: that| it| (?:the )?(?:last )?(\w+) bars?)?", text)
    if match:
        return "loop.grab", {"bars": number(match[1] or "four")}
    if re.fullmatch(r"(?:lift|raise|build|pick up) (?:the )?(?:piece|journey|music)|pick it up", text):
        return "journey.bend", {"direction": "up"}
    if re.fullmatch(r"(?:ease|bring|take) (?:it|the piece|the journey|the music) down|lower the (?:piece|journey|music)", text):
        return "journey.bend", {"direction": "down"}

    # The journey controls overall intensity. A named part instead takes one
    # step on its soft/intense axis, and only when that part can be shaped.
    intensity = re.fullmatch(
        r"(increase|decrease|raise|lower|turn up|turn down|more|less) (?:the )?"
        r"(?:intensity(?: (?:of|for|on) (.+))?|(.+?)(?:['’]s)? intensity)", text)
    comparative = re.fullmatch(r"make (.+?) (more|less) intense", text)
    if intensity or comparative:
        target = (intensity[2] or intensity[3]) if intensity else comparative[1]
        up = (intensity[1] if intensity else comparative[2]) in ("increase", "raise", "turn up", "more")
        if not target or re.fullmatch(r"(?:the )?(?:piece|music|journey)", target):
            return "journey.bend", {"direction": "up" if up else "down"}
        return "instrument.step", {"slot": slot(target), "toward": "intense" if up else "soft"}

    if re.fullmatch(r"bring (?:the )?drums (?:back |in )?with brushes", text):
        text = "bring in drums with brushes"
    match = re.fullmatch(r"(?:add|bring in|introduce) (.+)", text)
    if match:
        query = re.sub(r"^(?:the|a|an) ", "", match[1])
        default = DEFAULT_SOUND.get(query)
        current = part(clean(default)) if default else None
        if not current:
            current = part(query)
        if current:
            if current["percent"]:
                raise ValueError("That instrument is already in the mix.")
            return "instrument.weight", {"slot": current["slot"], "percent": 30}
        if not s["free"]:
            raise ValueError("All five instrument slots are occupied.")
        names = [name for name in s["available"] if clean(name) == clean(default or query)]
        if not names:
            names = [name for name in s["available"] if set(query.split()) <= set(clean(name).split())]
        if len(names) != 1:
            raise ValueError("Name one available sound from the instrument list.")
        return "instrument.add", {"sound": names[0]}

    match = re.fullmatch(r"(?:let|make|have|set) (.+?) (?:come |play |to )?(in waves|waves|on touch|touch|always)", text)
    if match:
        return "instrument.when", {"slot": slot(match[1]), "mode": match[2].split()[-1]}
    match = re.fullmatch(r"make (.+?) (?:more )?(soft|softer|intense|still|moving|close|closer|vast)", text)
    if match:
        toward = {"softer": "soft", "closer": "close"}.get(match[2], match[2])
        return "instrument.step", {"slot": slot(match[1]), "toward": toward}
    match = re.fullmatch(r"(bow|pluck|strike|swell|glide) (.+)|play (.+) naturally", text)
    if match:
        return "instrument.articulation", {"slot": slot(match[2] or match[3]), "style": match[1] or "natural"}

    # The same fader language applies to a loop or an instrument.
    level = re.fullmatch(r"(?:set|take|turn|bring) (.+?) (?:up |down )?to (?:a )?(\d+|quarter|half|full)(?:%| percent)?", text)
    relative = re.fullmatch(r"(mute|more|less|raise|lower|turn up|turn down) (.+)", text)
    if level:
        target = level[1]
        value = {"quarter": 25, "half": 50, "full": 100}.get(level[2], number(level[2]))
    elif relative:
        target, value = relative[2], None
    else:
        raise ValueError("Try one instrument, journey or loop change at a time.")
    loop = re.fullmatch(r"(?:the )?loop(?: (\w+))?", target)
    if loop:
        if not loop[1] and len(s["loops"]) != 1:
            raise ValueError("Name the loop number.")
        k = number(loop[1]) if loop[1] else s["loops"][0]
        if k not in s["loops"] or not 1 <= k <= 4:
            raise ValueError("That loop is not active.")
        tool, old = "loop.level", s["loop_levels"][k - 1]
    else:
        k = slot(target)
        tool, old = "instrument.weight", next(p["percent"] for p in s["parts"] if p["slot"] == k)
    if relative:
        delta = 15 if relative[1] in ("more", "raise", "turn up") else -15
        value = 0 if relative[1] == "mute" else max(0, min(100, old + delta))
    return tool, {"slot": k, "percent": value}


class LocalModel:
    def __init__(self, surface):
        self.surface = surface

    def infer(self, *, observation, **kwargs):
        name, args = choose(observation.payload["words"], self.surface)
        return [cue.ToolCall(tool=name, arguments=args)]


def propose(words, surface):
    tools = music_tools(surface)
    if cue is None:
        return validate(tools, *choose(words, surface))

    def map_call(call, context):
        return [validate(tools, call.tool, call.arguments)]

    actions = []
    for name, (description, choices) in tools.items():
        properties = {k: {"type": "integer" if type(v[0]) is int else "string", "enum": list(v)}
                      for k, v in choices.items()}
        schema = {"type": "object", "properties": properties, "required": list(choices),
                  "additionalProperties": False}
        actions.append(cue.MappedActionTool(name, description, schema, mapper=map_call))
    harness = cue.SemanticHarness(
        heartbeats=[cue.ObservationTypeHeartbeat("music.request")],
        programs=[cue.SemanticProgram("ava", LocalModel(surface), allowed_tools=list(tools))],
        tools=actions)
    result = harness.ingest(cue.Observation("music.request", {"words": words},
                                          source="player", id=str(surface["revision"])))
    if len(result.tool_results) == 1:
        answer = result.tool_results[0]
        if answer.status == "ok" and len(answer.actions) == 1:
            return answer.actions[0]
    raise ValueError("No eligible change for this request.")


def respond(line):
    try:
        request = json.loads(line)
        return propose(request["words"], request["surface"])
    except ValueError as error:
        return {"tool": "observe.pass", "reason": str(error)}
    except Exception:
        # A malformed request must not desynchronise the app's line protocol.
        return {"tool": "observe.pass", "reason": "Could not read the current controls."}


if __name__ == "__main__":
    for line in sys.stdin:
        print(json.dumps(respond(line)), flush=True)
