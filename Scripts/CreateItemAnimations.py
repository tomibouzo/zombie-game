"""Builds the first-person arm clips for held items that are not weapons.

They use the same method as CreateWeaponAnimations.py: additive clips for the "Arms" slot of
ABP_FP_Weapon, measured from the knife's view pose. That script must have been run once before.

Run with UnrealEditor-Cmd, -EnablePlugins=PythonScriptPlugin -run=pythonscript
and -script=<absolute path using forward slashes>. Safe to run again: it rebuilds its own assets only.
"""

import json
import math
import os
import sys
import unreal

sys.path.insert(0, os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), "Scripts"))
sys.dont_write_bytecode = True
import CreateWeaponAnimations as W

V, vec, unit, mix = W.V, W.vec, W.unit, W.mix
ITEMS = "/Game/Items/Anims/"


def hand(side, fingers, thumb):
    """World rotation of a hand from where its fingers and its thumb side point."""
    sign = -1.0 if side == "r" else 1.0
    return W.ML.make_rot_from_xz(unit(fingers) * sign, unit(thumb) * -sign).quaternion()


def main():
    with open(os.path.join(W.SCRIPT_FOLDER, "WeaponViewPoses.json"), encoding="utf-8") as file:
        poses = json.load(file)
    aim = W.load(W.SOURCE + "Pistol/MF_Pistol_Idle_ADS")
    base = W.load(W.KNIFE + "AS_Knife_ViewBase")
    guard = W.Pose(W.load(W.SOURCE + "Unarmed/Attack/MM_Attack_01"), 0.0)
    relaxed = W.Pose(W.load(W.SOURCE + "Unarmed/MM_Idle"), 0.0)
    clip_aim = W.Pose(aim, 0.0)
    view = W.ViewPose(aim, poses["knife"])
    bones = {b: view.local(b) for b in view.data}
    head = view.world("head").translation
    fingers = {s: W.hand_bones(s, view.data) for s in "rl"}
    low_left = (vec(-20, 26, -36), guard.world("hand_l").rotation)

    def pose(right, left=low_left, open_right=0.0, open_left=0.0):
        """Positions are right, forward, up from the eyes' bone; open loosens the fingers."""
        result = {}
        for side, (position, rotation), loosen, hint in (("r", right, open_right, view), ("l", left, open_left, guard)):
            weight = 0.0 if side == "r" else 1.0
            result.update(W.solve_arm(side, view, bones, hint, weight, head + position, rotation))
            for bone in fingers[side]:
                closed = bones[bone].rotation if side == "r" else guard.local(bone).rotation
                result[bone] = W.slerp(closed, relaxed.local(bone).rotation, loosen)
        return result

    def blend(a, b, alpha):
        return mix(a[0], b[0], alpha), W.slerp(a[1], b[1], alpha)

    def make(name, seconds, frame):
        W.build(ITEMS + name, seconds, frame, aim, view, base)

    def sway(time):
        time = min(time, aim.get_play_length())
        return W.Pose(aim, time).from_head("hand_r") - clip_aim.from_head("hand_r")

    # A can or bottle stands in a loose fist, thumb up.
    item = (vec(16, 42, -14), hand("r", vec(-.5, .85, .15), vec(-.1, -.1, 1)))
    # The flashlight's handle crosses the palm (-.85 X, .5 Z of the hand) and points where the player looks.
    along, above = unit(vec(-.08, 1, .04)), V(0, 0, 1)
    light = (vec(17, 42, -14), hand("r", along * .862 - above * .507, along * .507 + above * .862))
    lowered = vec(4, -14, -28)

    for name, ready, loose in (("Item", item, .45), ("Flashlight", light, .1)):
        make("AS_%s_Hold" % name, aim.get_play_length(),
             lambda t, r=ready, o=loose: pose((r[0] + sway(t), r[1]), open_right=o))
        rise = W.curve([(0, 1), (.4, 0)])
        make("AS_%s_Draw" % name, .4, lambda t, r=ready, o=loose: pose((r[0] + lowered * rise(t), r[1]), open_right=o))

    # Bandage: the left forearm comes across the view and the roll circles it three times.
    wounded = (vec(9, 42, -11), hand("l", vec(.95, .25, .1), vec(0, -.2, 1)))
    forearm = wounded[0] - unit(vec(.95, .25, .1)) * 9
    reach = unit(vec(-.9, .4, -.15))
    wrap_rotation = hand("r", reach, vec(.1, .2, 1))
    bind = W.curve([(0, 0), (.45, 1), (2.6, 1), (3, 0)])

    def bandage(time):
        angle = 2 * math.pi * 3 * min(max((time - .35) / 2.3, 0), 1)
        ring = forearm + vec(0, 3 + math.sin(angle) * 5, math.cos(angle) * 8)
        alpha = bind(time)
        return pose(blend(item, (ring - reach * 8, wrap_rotation), alpha), blend(low_left, wounded, alpha), .45, .5 * alpha)

    make("AS_Bandage_Use", 3.0, bandage)

    # Eating and drinking: the open top is tipped towards the mouth, just below the view's centre.
    mouth = (vec(10, 36, -12), hand("r", vec(-.85, .5, .1), vec(-.15, -.6, .8)))
    lift = W.curve([(0, 0), (.5, 1), (2.1, 1), (2.5, 0)])

    def consume(time):
        target = (mouth[0] + vec(0, 0, .8 * math.sin(time * 2 * math.pi * 1.6)), mouth[1])
        return pose(blend(item, target, lift(time)), open_right=.45)

    make("AS_Item_Consume", 2.5, consume)


main()
