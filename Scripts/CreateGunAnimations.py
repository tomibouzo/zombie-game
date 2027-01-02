"""Builds the first-person arm clips for the guns held with two hands: MP7, M4 and pump shotgun.

They use the same method as CreateWeaponAnimations.py: additive clips for the "Arms" slot of ABP_FP_Weapon,
measured from the "rifle" view pose. Positions below follow the simple models in DroppedItem.cpp and the
grip points in GunLooks in PlayerWeaponComponent.cpp; change them together.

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

V, vec, unit, mix, curve = W.V, W.vec, W.unit, W.mix, W.curve
FORWARD = V(0, 1, 0)


def left_hand(fingers, thumb):
    """World rotation of the left hand from where its fingers and its thumb side point."""
    return W.ML.make_rot_from_xz(unit(fingers), unit(thumb) * -1.0).quaternion()


def rotate(rotation, v):
    return W.ML.quat_rotate_vector(rotation, v)


UNDER = left_hand(vec(.8, .45, .3), vec(-.4, .85, .1))
FIST = left_hand(vec(.45, .9, 0), vec(0, 0, 1))
POUCH = vec(-15, 22, -42)
# While sprinting, a long gun is carried across the body with its barrel low and to the left.
# A gun with "lift" is held that much higher: the shotgun has no tall sights that would stay in view.
SPRINT = dict(move=(3, -3, -1), pitch=-14, yaw=-38)

# grip: the model's grip point (forward, up). hand: the right wrist, from the head (right, forward, up).
# support and load: where the left palm goes, in the model's space (forward, up). gap: how far the palm's
# centre is from that point.
GUNS = {
    "MP7": dict(grip=(-4, 2), hand=(12, 27, -16), support=(9, 0), rotation=FIST, gap=1.5, load=(-4, -12), seconds=2.2, fire=.1, kick=1.0),
    "M4": dict(grip=(-16, .5), hand=(12, 22, -17), support=(7, 6), rotation=UNDER, gap=4, load=(-4, -11), seconds=2.5, fire=.14, kick=1.6),
    "PumpShotgun": dict(grip=(-17, -.5), hand=(12, 20, -17), support=(4, 2.2), rotation=UNDER, gap=4, load=(-6, -2), seconds=.6, fire=.75, kick=4.0, lift=7),
}


def use_hand_placement():
    """Gives the arm blueprint the parent class that keeps the left hand on two-handed guns."""
    path = "/Game/Weapons/Anims/ABP_FP_Weapon"
    parent = unreal.load_class(None, "/Script/prototype3.WeaponViewAnimInstance")
    blueprint = W.load(path)
    if not unreal.MathLibrary.class_is_child_of(unreal.load_class(None, path + ".ABP_FP_Weapon_C"), parent):
        unreal.BlueprintEditorLibrary.reparent_blueprint(blueprint, parent)
        if not W.ASSETS.save_loaded_asset(blueprint):
            raise RuntimeError("Failed to save " + path)
        unreal.log("Reparented " + path)


def build_pistol_sprint(aim, poses):
    """Both hands lower the pistol together, so it stays between them."""
    rest = W.ViewPose(aim, poses["pistol"])
    bones = {b: rest.local(b) for b in rest.data}
    wrist, tilt = rest.world("hand_r").translation, W.turn(V(1, 0, 0), -28)
    result = {}
    for side in "rl":
        hand = rest.world("hand_" + side)
        place = wrist + vec(-4, -6, -4) + rotate(tilt, hand.translation - wrist)
        result.update(W.solve_arm(side, rest, bones, rest, 0.0, place, W.qmul(tilt, hand.rotation)))
    base = W.load("/Game/Weapons/Pistol/Anims/AS_Pistol_ViewBase")
    W.build("/Game/Weapons/Pistol/Anims/AS_Pistol_Sprint", 1.0, lambda t: result, aim, rest, base)


def main():
    with open(os.path.join(W.SCRIPT_FOLDER, "WeaponViewPoses.json"), encoding="utf-8") as file:
        poses = json.load(file)
    aim = W.load(W.SOURCE + "Pistol/MF_Pistol_Idle_ADS")
    rifle = W.Pose(W.load(W.SOURCE + "Rifle/MF_Rifle_Idle_ADS"), 0.0)
    guard = W.Pose(W.load(W.SOURCE + "Unarmed/Attack/MM_Attack_01"), 0.0)
    view = W.ViewPose(aim, poses["rifle"])
    # The left shoulder comes forward to reach the front of the gun.
    chest = view.world("spine_05").rotation
    forward_shoulder = W.qmul(W.turn(V(0, 0, 1), 28), view.world("clavicle_l").rotation)
    clavicle = W.qmul(unreal.Quat(-chest.x, -chest.y, -chest.z, chest.w), forward_shoulder)
    measured, view = view, W.ViewPose(aim, poses["rifle"], {"clavicle_l": clavicle})
    moved = W.ML.transform_location(view.world("clavicle_l"), view.local("upperarm_l").translation) \
        - W.ML.transform_location(measured.world("clavicle_l"), view.local("upperarm_l").translation)
    unreal.log("Left shoulder moved forward by %.1f cm" % moved.y)
    bones = {b: view.local(b) for b in view.data}
    head = view.world("head").translation
    level = view.world("hand_r").rotation
    # From the wrist to the grip socket, while the gun points ahead.
    socket = vec(-2.05, 7.01, 0)
    left_fingers = W.hand_bones("l", view.data)
    base = W.build("/Game/Weapons/Rifle/Anims/AS_Rifle_ViewBase", .1, lambda t: {}, aim, measured)

    build_pistol_sprint(aim, poses)

    for name, gun in GUNS.items():
        rest = head + vec(*gun["hand"])
        fist = guard if gun["rotation"] is FIST else rifle
        missing, places = {}, []

        def point(at):
            """A point of the model, from the grip socket, while the gun points ahead."""
            return vec(0, at[0] - gun["grip"][0], at[1] - gun["grip"][1])

        def pose(move=V(0, 0, 0), pitch=0.0, roll=0.0, slide=0.0, load=0.0, pouch=0.0, yaw=0.0):
            """Moves and turns the whole gun. load and pouch take the left hand from its support to other places."""
            turn = W.qmul(W.turn(V(0, 0, 1), yaw), W.qmul(W.turn(FORWARD, roll), W.turn(V(1, 0, 0), pitch)))
            wrist = rest + move
            result = W.solve_arm("r", view, bones, view, 0.0, wrist, W.qmul(turn, level))
            rotation = W.qmul(turn, gun["rotation"])
            palm = rotate(rotation, V(9, -gun["gap"], 0))
            held = wrist + rotate(turn, socket + point((gun["support"][0] - slide, gun["support"][1]))) - palm
            held = mix(held, wrist + rotate(turn, socket + point(gun["load"])) - palm, load)
            held = mix(held, head + POUCH, pouch)
            shoulder = W.ML.transform_location(view.world("clavicle_l"), bones["upperarm_l"].translation)
            reach = (W.length(bones["lowerarm_l"].translation) + W.length(bones["hand_l"].translation)) * .985
            place = "pouch" if pouch > .5 else "load" if load > .5 else "support"
            missing[place] = round(max(missing.get(place, -99), W.length(held - shoulder) - reach), 1)
            result.update(W.solve_arm("l", view, bones, rifle, 1.0, held, rotation))
            result["clavicle_l"] = clavicle
            for bone in left_fingers:
                result[bone] = fist.local(bone).rotation
            # Where the left hand sits, seen from the right hand; WeaponViewAnimInstance.cpp keeps it there.
            right = W.qmul(turn, level)
            inverse = unreal.Quat(-right.x, -right.y, -right.z, right.w)
            place, turned = rotate(inverse, held - wrist), W.qmul(inverse, rotation)
            places.append((place.x, place.y, place.z, turned.x, turned.y, turned.z, turned.w, 1.0))
            return result

        def make(clip, seconds, frame):
            places.clear()
            built = W.build("/Game/Weapons/%s/Anims/AS_%s_%s" % (name, name, clip), seconds, frame, aim, measured, base)
            W.LIB.remove_all_curve_data(built)
            times = [i / W.FPS for i in range(len(places))]
            for index, part in enumerate(("X", "Y", "Z", "QX", "QY", "QZ", "QW", "Weight")):
                W.LIB.add_curve(built, "LeftHand_" + part, unreal.RawCurveTrackTypes.RCT_FLOAT)
                W.LIB.add_float_curve_keys(built, "LeftHand_" + part, times, [p[index] for p in places])
            if not W.ASSETS.save_loaded_asset(built):
                raise RuntimeError("Failed to save " + clip)

        # Pointing ahead, ready to shoot. The barrel moves by a hair on purpose: the engine's compression drops a
        # bone that never turns away from the base pose, and the wrist would then follow the forearm to the left.
        make("Hold", 4.0, lambda t: pose(pitch=.25 * math.sin(t * math.pi / 2)))
        make("Sprint", 1.0, lambda t: pose(vec(*SPRINT["move"]) + vec(0, 0, gun.get("lift", 0)), pitch=SPRINT["pitch"], yaw=SPRINT["yaw"]))
        lowered = curve([(0, 1), (.6, 0)])
        make("Draw", .6, lambda t: pose(vec(3, -4, -26) * lowered(t), pitch=-32 * lowered(t)))

        kick, seconds = gun["kick"], gun["fire"]
        back = curve([(0, 0), (.034, 1), (min(seconds, .3), 0)])

        def fire(t):
            # The pump moves from 0.25 s to 0.7 s after the shot, like PumpDelay and PumpSeconds in the code.
            pumped = math.sin(min(max((t - .25) / .45, 0), 1) * math.pi) if name == "PumpShotgun" else 0
            return pose(vec(0, -kick, kick * .25) * back(t) + vec(0, 0, -1.2) * pumped,
                        pitch=kick * .9 * back(t) + 3 * pumped, slide=7 * pumped)

        make("Fire", seconds, fire)

        def at(*keys):
            return curve([(k * gun["seconds"], v) for k, v in keys])

        if name == "PumpShotgun":
            load, pouch = at((.35, 0), (.45, 1), (.8, 1), (1, 0)), at((0, 0), (.38, 1), (.75, 0))
            tilt = at((0, 0), (.3, 1), (.8, 1), (1, 0))
        else:
            # The magazine is hidden from 22% to 50% of the reload, while the left hand swaps it.
            load, pouch = at((0, 0), (.1, 1), (.62, 1), (.85, 0)), at((.1, 0), (.26, 1), (.32, 1), (.5, 0))
            tilt = at((0, 0), (.15, 1), (.65, 1), (.95, 0))
        make("Reload", gun["seconds"], lambda t: pose(vec(-1.5, 0, 2.5) * tilt(t), 9 * tilt(t), -14 * tilt(t),
                                                      load=load(t), pouch=pouch(t)))
        unreal.log("LeftReach %s, cm beyond the arm (negative is fine): %s" % (name, missing))


use_hand_placement()
main()
