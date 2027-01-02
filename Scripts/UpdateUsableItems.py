"""Gives the canned beans, water bottle and scrap metal their working actions, and builds the scrap metal sound.

Run with UnrealEditor-Cmd, -EnablePlugins=PythonScriptPlugin -run=pythonscript
and -script=<absolute path using forward slashes>, after compiling the project.
Safe to run again: an item that already has its working action is left alone, so manual tuning is preserved.
Values are provisional.
"""

import math
import os
import random
import struct
import tempfile
import unreal
import wave

ITEMS = "/Game/Items/DA_Item_"
SOUND_FOLDER, SOUND_NAME = "/Game/Items/Audio", "S_ScrapMetal_Impact"
assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)


def load(item_id):
    item = assets.load_asset(ITEMS + item_id)
    if item is None:
        raise RuntimeError("Missing item: " + item_id)
    return item


def save(item, item_id):
    if not item.is_valid_definition():
        raise RuntimeError("Definition failed validation: " + item_id)
    if not assets.save_loaded_asset(item):
        raise RuntimeError("Failed to save " + item_id)
    unreal.log("Updated " + item_id)


def consumable(item_id, seconds, heal, ease):
    item = load(item_id)
    if isinstance(item.get_editor_property("secondary_action"), unreal.HealingItemActionData):
        unreal.log("Already usable: " + item_id)
        return
    action = unreal.new_object(unreal.HealingItemActionData, outer=item, name="SecondaryConsume")
    action.set_editor_property("use_seconds", seconds)
    action.set_editor_property("heal_amount", heal)
    action.set_editor_property("stamina_ease_seconds", ease)
    item.set_editor_property("secondary_action", action)
    save(item, item_id)


def throwable(item_id):
    item = load(item_id)
    if item.get_editor_property("primary_action") is not None:
        unreal.log("Already has a primary action: " + item_id)
        return
    tag = unreal.GameplayTag()
    if not tag.import_text('(TagName="Item.Action.Throw")'):
        raise RuntimeError("Missing gameplay tag Item.Action.Throw")
    action = unreal.new_object(unreal.IntentItemActionData, outer=item, name="PrimaryThrow")
    action.set_editor_property("action_tag", tag)
    item.set_editor_property("primary_action", action)
    save(item, item_id)


def impact_sound():
    """A short dull clank: metal overtones that are not in tune with each other, and a knock at the start."""
    if assets.does_asset_exist(SOUND_FOLDER + "/" + SOUND_NAME):
        unreal.log("Keeping the existing impact sound")
        return
    rate, rng, samples = 44100, random.Random(7), []
    tones = ((410, .30, 9), (873, .26, 12), (1391, .20, 16), (2217, .13, 22), (3489, .08, 30))
    for start, level in ((0.0, 1.0), (.17, .35), (.27, .16)):
        for i in range(int(rate * .6)):
            t = i / rate
            value = sum(a * math.sin(2 * math.pi * f * t) * math.exp(-d * t) for f, a, d in tones)
            value += rng.uniform(-1, 1) * .5 * math.exp(-120 * t)
            index = int(start * rate) + i
            samples.extend([0.0] * (index + 1 - len(samples)))
            samples[index] += value * level
    peak = max(abs(s) for s in samples)
    folder = tempfile.mkdtemp()
    path = os.path.join(folder, SOUND_NAME + ".wav")
    with wave.open(path, "wb") as file:
        file.setnchannels(1)
        file.setsampwidth(2)
        file.setframerate(rate)
        file.writeframes(b"".join(struct.pack("<h", int(s / peak * 26000)) for s in samples))
    task = unreal.AssetImportTask()
    for name, value in (("filename", path), ("destination_path", SOUND_FOLDER), ("destination_name", SOUND_NAME),
                        ("automated", True), ("save", True), ("replace_existing", False)):
        task.set_editor_property(name, value)
    unreal.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    os.remove(path)
    os.rmdir(folder)
    if not assets.does_asset_exist(SOUND_FOLDER + "/" + SOUND_NAME):
        raise RuntimeError("The impact sound was not imported")


# Food heals a little. Water refills stamina and makes running and sprinting cheaper for a minute.
consumable("CannedBeans", 4.0, 15.0, 0.0)
consumable("WaterBottle", 2.5, 0.0, 60.0)
impact_sound()
throwable("ScrapMetal")
