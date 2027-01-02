"""Builds the first-person knife and pistol arm animations from the mannequin clips.

The stock pistol and punch clips move the whole body. Playing them directly in first person would
move the camera, which is attached to the head. This script keeps only the motion of the arms,
measured from the head, and stores it as additive clips for the "Arms" slot of ABP_FP_Pistol.

WeaponViewPoses.json holds the pose that ABP_FP_Pistol gives the player while holding each weapon
(per bone: local rotation x y z w, local translation x y z). The clips are offsets from that pose.

Run with UnrealEditor-Cmd, -EnablePlugins=PythonScriptPlugin -run=pythonscript
and -script=<absolute path using forward slashes>. Safe to run again: it rebuilds its own assets only.
"""

import json
import math
import os
import unreal

LIB = unreal.AnimationLibrary
ML = unreal.MathLibrary
ASSETS = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
SOURCE = "/Game/Characters/Mannequins/Anims/"
PISTOL = "/Game/Weapons/Pistol/Anims/"
KNIFE = "/Game/Weapons/Knife/Anims/"
FPS = 30
SCRIPT_FOLDER = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Scripts")
ARM = ("clavicle", "upperarm", "lowerarm", "hand")

V = unreal.Vector


def vec(right, forward, up):
    """Mannequin component space faces +Y, so its right is -X."""
    return V(-right, forward, up)


def load(path):
    asset = unreal.load_asset(path)
    if asset is None:
        raise RuntimeError("Missing asset: " + path)
    return asset


class Pose:
    """Component-space reads of one clip."""

    chains = {}

    def __init__(self, clip, time):
        self.clip, self.time, self.cache = clip, time, {}

    def local(self, bone):
        return LIB.get_bone_pose_for_time(self.clip, bone, self.time, False)

    def world(self, bone):
        if bone not in self.cache:
            chain = Pose.chains.setdefault(bone, [str(b) for b in LIB.find_bone_path_to_root(self.clip, bone)])
            result = self.local(bone)
            for parent in chain[1:]:
                result = ML.compose_transforms(result, self.local(parent))
            self.cache[bone] = result
        return self.cache[bone]

    def from_head(self, bone):
        return self.world(bone).translation - self.world("head").translation


def stored_translations(clip, tracks):
    """Keys as stored, before the skeleton's translation retargeting, which reads apply again."""
    options = unreal.AnimPoseEvaluationOptions()
    options.set_editor_property("should_retarget", False)
    options.set_editor_property("evaluation_type", unreal.AnimDataEvalType.SOURCE)
    pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(clip, 0.0, options)
    return {t: unreal.AnimPoseExtensions.get_bone_pose(pose, t, unreal.AnimPoseSpaces.LOCAL).translation for t in tracks}


class ViewPose(Pose):
    """The measured in-game pose, optionally with some local rotations replaced."""

    def __init__(self, source, data, changes=None):
        super().__init__(source, 0.0)
        self.data, self.changes = data, changes or {}

    def local(self, bone):
        x, y, z, w, tx, ty, tz = self.data[bone]
        result = unreal.Transform()
        result.translation = V(tx, ty, tz)
        result.rotation = self.changes.get(bone, unreal.Quat(x, y, z, w))
        result.scale3d = V(1, 1, 1)
        return result


def length(v):
    return math.sqrt(v.x * v.x + v.y * v.y + v.z * v.z)


def unit(v):
    return v * (1.0 / max(length(v), 1e-6))


def dot(a, b):
    return a.x * b.x + a.y * b.y + a.z * b.z


def cross(a, b):
    return V(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x)


def qmul(a, b):
    """Applies b first, then a."""
    return unreal.Quat(
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z)


def between(a, b):
    a, b = unit(a), unit(b)
    axis, w = cross(a, b), 1.0 + dot(a, b)
    size = math.sqrt(dot(axis, axis) + w * w)
    return unreal.Quat(axis.x / size, axis.y / size, axis.z / size, w / size)


def turn(axis, degrees):
    half = math.radians(degrees) * .5
    axis = unit(axis) * math.sin(half)
    return unreal.Quat(axis.x, axis.y, axis.z, math.cos(half))


def slerp(a, b, alpha):
    d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w
    s = -1.0 if d < 0 else 1.0
    d = min(abs(d), 1.0)
    if d > .9995:
        p, q = 1 - alpha, alpha * s
    else:
        t = math.acos(d)
        p, q = math.sin((1 - alpha) * t) / math.sin(t), s * math.sin(alpha * t) / math.sin(t)
    x, y, z, w = a.x * p + b.x * q, a.y * p + b.y * q, a.z * p + b.z * q, a.w * p + b.w * q
    n = math.sqrt(x * x + y * y + z * z + w * w)
    return unreal.Quat(x / n, y / n, z / n, w / n)


def mix(a, b, alpha):
    return a * (1 - alpha) + b * alpha


def solve_arm(side, base, base_locals, clip, weight, hand_position, hand_rotation):
    """Two-bone reach with the body fixed; the elbow keeps the direction it has in the clip."""
    clavicle, upper, lower, hand = (b + "_" + side for b in ARM)
    clav_world = base.world(clavicle)
    upper_local = base_locals[upper]
    shoulder = ML.transform_location(clav_world, upper_local.translation)
    a, b = length(base_locals[lower].translation), length(base_locals[hand].translation)
    reach = hand_position - shoulder
    distance = min(max(length(reach), abs(a - b) + 1.0), (a + b) * .985)
    direction = unit(reach)
    target = shoulder + direction * distance
    hint = mix(base.from_head(lower), clip.from_head(lower), weight) + base.world("head").translation - shoulder
    side_axis = unit(hint - direction * dot(hint, direction))
    along = (a * a - b * b + distance * distance) / (2 * distance)
    elbow = shoulder + direction * along + side_axis * math.sqrt(max(a * a - along * along, 0.0))

    def aimed(bone, child, wanted):
        rotation = slerp(base.world(bone).rotation, clip.world(bone).rotation, weight)
        # Bones point at their child along the child's local offset.
        current = ML.quat_rotate_vector(rotation, base_locals[child].translation)
        return qmul(between(current, wanted), rotation)

    upper_rotation = aimed(upper, lower, elbow - shoulder)
    lower_rotation = aimed(lower, hand, target - elbow)

    def relative(rotation, parent):
        return qmul(unreal.Quat(-parent.x, -parent.y, -parent.z, parent.w), rotation)

    return {
        upper: relative(upper_rotation, clav_world.rotation),
        lower: relative(lower_rotation, upper_rotation),
        hand: relative(hand_rotation, lower_rotation),
    }


def build(path, seconds, frame, source, base=None, additive_base=None):
    """frame(time) returns {bone: local rotation}; other bones hold base, or the source clip's first frame."""
    clip = unreal.load_asset(path) if ASSETS.does_asset_exist(path) else None
    clip = clip or ASSETS.duplicate_asset(SOURCE + "Pistol/MF_Pistol_Idle_ADS", path)
    if clip is None:
        raise RuntimeError("Cannot create " + path)
    LIB.remove_all_animation_notify_tracks(clip)
    count = max(int(round(seconds * FPS)), 1)
    tracks = [str(t) for t in LIB.get_animation_track_names(source)]
    stored = stored_translations(source, tracks)
    first = Pose(source, 0.0)
    rest = {t: (base if base is not None and t in base.data else first).local(t).rotation for t in tracks}
    frames = [frame(i / FPS) for i in range(count + 1)]
    unknown = {b for f in frames for b in f} - set(tracks)
    if unknown:
        raise RuntimeError("Untracked bones: " + str(sorted(unknown)))
    controller = clip.controller
    controller.open_bracket("Build weapon clip", False)
    controller.set_frame_rate(unreal.FrameRate(FPS, 1), False)
    controller.set_number_of_frames(unreal.FrameNumber(count), False)
    for track in tracks:
        if not controller.set_bone_track_keys(track, [stored[track]] * (count + 1), [f.get(track, rest[track]) for f in frames],
                                              [V(1, 1, 1)] * (count + 1), False):
            raise RuntimeError("Cannot key " + track)
    controller.close_bracket(False)
    clip.set_editor_property("enable_root_motion", False)
    if additive_base is not None:
        clip.set_editor_property("additive_anim_type", unreal.AdditiveAnimationType.AAT_ROTATION_OFFSET_MESH_SPACE)
        clip.set_editor_property("ref_pose_type", unreal.AdditiveBasePoseType.ABPT_ANIM_FRAME)
        clip.set_editor_property("ref_pose_seq", additive_base)
        clip.set_editor_property("ref_frame_index", 0)
    if not ASSETS.save_loaded_asset(clip):
        raise RuntimeError("Failed to save " + path)
    unreal.log("Built %s: %.2f s" % (path, clip.get_play_length()))
    return clip


def hand_bones(side, tracks):
    fingers = ("thumb", "index", "middle", "ring", "pinky")
    return [t for t in tracks if t.endswith("_" + side) and t.startswith(fingers)]


def arms_from_clip(rest, source, clip_time, weight_at, sides, offset=V(0, 0, 0)):
    """Moves the hands from the resting pose along the path they have in the clip, measured from the head."""
    locals_ = {b: rest.local(b) for b in rest.data}
    fingers = {s: hand_bones(s, rest.data) for s in "rl"}

    def frame(time):
        clip, weight, result = Pose(source, clip_time(time)), weight_at(time), dict(rest.changes)
        for side in sides:
            hand = "hand_" + side
            position = rest.world("head").translation + mix(rest.from_head(hand), clip.from_head(hand) + offset, weight)
            rotation = slerp(rest.world(hand).rotation, clip.world(hand).rotation, weight)
            result.update(solve_arm(side, rest, locals_, clip, weight, position, rotation))
            for bone in fingers[side]:
                result[bone] = slerp(locals_[bone].rotation, clip.local(bone).rotation, weight)
        return result

    return frame


def curve(keys):
    """Smooth interpolation through (time, value) pairs."""
    def value(time):
        if time <= keys[0][0]:
            return keys[0][1]
        for (t0, v0), (t1, v1) in zip(keys, keys[1:]):
            if time <= t1:
                x = (time - t0) / (t1 - t0)
                return v0 + (v1 - v0) * x * x * (3 - 2 * x)
        return keys[-1][1]
    return value


def main():
    with open(os.path.join(SCRIPT_FOLDER, "WeaponViewPoses.json"), encoding="utf-8") as file:
        poses = json.load(file)
    aim = load(SOURCE + "Pistol/MF_Pistol_Idle_ADS")
    punch = load(SOURCE + "Unarmed/Attack/MM_Attack_01")
    draw = load(SOURCE + "Pistol/MM_Pistol_Equip")
    clip_aim = Pose(aim, 0.0)

    # Pistol. Both hands share one offset, so the left hand still meets the magazine.
    pistol = ViewPose(aim, poses["pistol"])
    pistol_base = build(PISTOL + "AS_Pistol_ViewBase", .1, lambda t: {}, aim, pistol)
    offset = pistol.from_head("hand_r") - clip_aim.from_head("hand_r")
    # The first 0.5 s of the draw clip holsters the weapon, so only the draw is used.
    build(PISTOL + "AS_Pistol_Draw", .6, arms_from_clip(
        pistol, draw, curve([(0, .5), (.6, 1.4)]), curve([(0, 1), (.25, 1), (.6, 0)]), "rl", offset), aim, pistol, pistol_base)
    build(PISTOL + "AS_Pistol_Reload", 2.0, arms_from_clip(
        pistol, load(SOURCE + "Pistol/MM_Pistol_Reload"), lambda t: t, curve([(0, 0), (.25, 1), (1.7, 1), (2, 0)]), "rl", offset),
        aim, pistol, pistol_base)
    build(PISTOL + "AS_Pistol_DryFire", .4, arms_from_clip(
        pistol, load(SOURCE + "Pistol/MM_Pistol_DryFire"), lambda t: t, curve([(0, 0), (.15, .35), (.4, 0)]), "rl", offset),
        aim, pistol, pistol_base)

    # Knife body pose: closed fists, right arm forward and left arm on guard. ABP_TP_Knife layers it over walking.
    guard = Pose(punch, 0.0)
    tracks = [str(t) for t in LIB.get_animation_track_names(aim)]
    clip_locals = {t: clip_aim.local(t) for t in tracks}
    hold = {b: guard.local(b).rotation for side in "rl" for b in hand_bones(side, tracks)}
    head = clip_aim.world("head").translation
    hold.update(solve_arm("r", clip_aim, clip_locals, clip_aim, 0.0, head + vec(17, 39, -16), clip_aim.world("hand_r").rotation))
    hold.update(solve_arm("l", clip_aim, clip_locals, guard, 1.0, head + guard.from_head("hand_l"), guard.world("hand_l").rotation))
    build(KNIFE + "AS_Knife_Hold", 1.0, lambda t: hold, aim)

    # Knife view. The animation blueprint places both hands on a pistol grip: lower the left one and angle the blade.
    knife = ViewPose(aim, poses["knife"])
    knife_base = build(KNIFE + "AS_Knife_ViewBase", .1, lambda t: {}, aim, knife)
    knife_locals = {b: knife.local(b) for b in knife.data}
    head = knife.world("head").translation
    blade_up = qmul(turn(V(0, 0, 1), -18), qmul(turn(V(1, 0, 0), 22), knife.world("hand_r").rotation))

    def ready(sway=V(0, 0, 0)):
        pose = solve_arm("r", knife, knife_locals, knife, 0.0, head + vec(18, 43, -17) + sway, blade_up)
        pose.update(solve_arm("l", knife, knife_locals, guard, 1.0, head + vec(-20, 26, -36), guard.world("hand_l").rotation))
        return pose

    def breathing(time):
        sway = Pose(aim, min(time, aim.get_play_length())).from_head("hand_r") - clip_aim.from_head("hand_r")
        return ready(sway)

    build(KNIFE + "AS_Knife_Ready", aim.get_play_length(), breathing, aim, knife, knife_base)
    rest = ViewPose(aim, poses["knife"], ready())
    build(KNIFE + "AS_Knife_Draw", .4, arms_from_clip(
        rest, draw, curve([(0, .55), (.4, 1.0)]), curve([(0, 1), (.4, 0)]), "r"), aim, knife, knife_base)
    # Contact at 0.2 s, matching the hit check in the player melee component. Raised to cross the view.
    build(KNIFE + "AS_Knife_Slash", .6, arms_from_clip(
        rest, punch, curve([(0, .2), (.1, .25), (.2, .4), (.3, .5), (.6, .6)]),
        curve([(0, 0), (.1, .55), (.2, 1), (.3, 1), (.6, 0)]), "r", vec(0, 0, 7)), aim, knife, knife_base)


if __name__ == "__main__":
    main()
