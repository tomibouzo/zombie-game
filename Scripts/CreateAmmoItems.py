"""Creates the rounds, ammunition boxes, magazines and new guns, and gives the pistol its magazine.

Run with UnrealEditor-Cmd, -EnablePlugins=PythonScriptPlugin -run=pythonscript
and -script=<absolute path using forward slashes>, after compiling the project.
Safe to run again: existing items are kept, so manual tuning is preserved.
All values are provisional.
"""

import unreal

FOLDER = "/Game/Items"
assets = unreal.get_editor_subsystem(unreal.EditorAssetSubsystem)
tools = unreal.AssetToolsHelpers.get_asset_tools()
factory = unreal.DataAssetFactory()
factory.set_editor_property("data_asset_class", unreal.ItemDefinition)
Role = unreal.AmmoRole

# ID, name, kg of one round, most rounds in one sack, rounds in a new box
CALIBERS = [
    ("9mm", "9 mm", .012, 40, 20),
    ("46mm", "4.6 mm", .0065, 60, 40),
    ("556mm", "5.56 mm", .012, 40, 30),
    ("12Gauge", "12-gauge", .045, 12, 10),
]
# ID, name, caliber, rounds, kg
MAGAZINES = [
    ("PistolMagazine", "Pistol magazine", "9mm", 10, .25),
    ("MP7Magazine", "MP7 magazine", "46mm", 30, .35),
    ("M4Magazine", "M4 magazine", "556mm", 30, .45),
]
# ID, name, description, kg, magazine, then the values that differ from the pistol's
GUNS = [
    ("MP7", "MP7", "A small machine gun. Fires very fast; each bullet is weak.", 1.9, "MP7Magazine", dict(
        damage=14, impact=12, automatic=True, fire_interval=.075, reload_seconds=2.2, hip_spread=3, moving_spread=1.5,
        running_spread=4, spread_per_shot=.3, max_shot_spread=5, spread_recovery=8, aim_spread=.3, recoil_pitch=.35, aim_seconds=.2, aim_zoom=20, loudness=3.6, sound_pitch=1.6)),
    ("M4", "M4", "An automatic rifle. Every shot hits hard and carries far.", 3.0, "M4Magazine", dict(
        damage=35, impact=30, automatic=True, fire_interval=.11, reload_seconds=2.5, range=9000, hip_spread=3.5, moving_spread=2.5,
        running_spread=6, spread_per_shot=.6, max_shot_spread=6, spread_recovery=8, aim_spread=.2, recoil_pitch=.75, aim_seconds=.26, aim_zoom=28, loudness=5.7, sound_pitch=1.0)),
    ("PumpShotgun", "Pump shotgun", "Loaded one shell at a time. Devastating up close, useless far away.", 3.2, None, dict(
        damage=12, impact=10, pellets=8, fire_interval=.9, reload_seconds=.6, range=3000, hip_spread=4.5, moving_spread=1.5,
        running_spread=3.5, spread_per_shot=1.5, max_shot_spread=3, spread_recovery=3, aim_spread=3, recoil_pitch=3.2, aim_seconds=.26, aim_zoom=14, loudness=5.7, sound_pitch=.75)),
]


def tag(name):
    value = unreal.GameplayTag()
    if not value.import_text('(TagName="' + name + '")'):
        raise RuntimeError("Missing gameplay tag: " + name)
    return value


def path(item_id):
    return "%s/DA_Item_%s" % (FOLDER, item_id)


def load(item_id):
    item = assets.load_asset(path(item_id))
    if item is None:
        raise RuntimeError("Missing item: " + item_id)
    return item


def ammo(role, rounds=None, capacity=0, magazine=None):
    data = unreal.ItemAmmoData()
    data.set_editor_property("role", role)
    data.set_editor_property("rounds", load(rounds) if rounds else None)
    data.set_editor_property("capacity", capacity)
    data.set_editor_property("magazines", [load(magazine)] if magazine else [])
    return data


def save(item, item_id):
    if not item.is_valid_definition():
        raise RuntimeError("Definition failed validation: " + item_id)
    if not assets.save_loaded_asset(item):
        raise RuntimeError("Failed to save " + item_id)
    unreal.log("Saved " + item_id)


def create(item_id, name, description, category, kg, stack, data, finish=None):
    if assets.does_asset_exist(path(item_id)):
        unreal.log("Keeping " + item_id)
        return
    item = tools.create_asset("DA_Item_" + item_id, FOLDER, unreal.ItemDefinition, factory)
    if item is None:
        raise RuntimeError("Failed to create " + item_id)
    traits = unreal.GameplayTagContainer()
    if not traits.import_text('(GameplayTags=((TagName="Item.Trait.Handheld")))'):
        raise RuntimeError("Missing handheld trait")
    for key, value in (("item_id", item_id), ("display_name", name), ("description", description), ("mass_kg", kg),
                       ("max_stack_size", stack), ("category", tag("Item.Category." + category)), ("traits", traits), ("ammo", data)):
        item.set_editor_property(key, value)
    if finish:
        finish(item)
    save(item, item_id)


def gun(values):
    def finish(item):
        stats = unreal.GunStats()
        for key, value in values.items():
            stats.set_editor_property(key, value)
        item.set_editor_property("gun", stats)
        for slot, intent in (("primary_action", "Fire"), ("secondary_action", "Aim")):
            action = unreal.new_object(unreal.IntentItemActionData, outer=item, name=intent + "Intent")
            action.set_editor_property("action_tag", tag("Item.Action." + intent))
            item.set_editor_property(slot, action)
    return finish


for caliber, label, kg, sack, box in CALIBERS:
    shells = caliber == "12Gauge"
    create("Ammo" + caliber, label + (" shells" if shells else " rounds"), "Loose ammunition in a small cloth sack.",
           "Ammo.Rounds", kg, sack, ammo(Role.ROUNDS))
    create("AmmoBox" + caliber, label + " box", "Open it in the inventory to take the %s out." % ("shells" if shells else "rounds"),
           "Ammo.Box", round(kg * box + .03, 3), 1, ammo(Role.BOX, "Ammo" + caliber, box))
for item_id, name, caliber, capacity, kg in MAGAZINES:
    create(item_id, name, "Holds %d rounds. Reload it in the inventory." % capacity, "Ammo.Magazine", kg, 1,
           ammo(Role.MAGAZINE, "Ammo" + caliber, capacity))
for item_id, name, description, kg, magazine, values in GUNS:
    data = ammo(Role.GUN, magazine=magazine) if magazine else ammo(Role.GUN, "Ammo12Gauge", 5)
    create(item_id, name, description, "Weapon.Firearm", kg, 1, data, gun(values))

pistol = load("Pistol")
if pistol.get_editor_property("ammo").get_editor_property("role") == Role.GUN:
    unreal.log("Keeping Pistol")
else:
    # Its firing values are the defaults of GunStats.
    pistol.set_editor_property("ammo", ammo(Role.GUN, magazine="PistolMagazine"))
    save(pistol, "Pistol")
unreal.log("Ammunition items complete.")
