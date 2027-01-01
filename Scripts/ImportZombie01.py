"""Import the Zombie 01 model onto the existing mannequin skeleton.

Run in the editor with ZOMBIE01_SOURCE set to the folder that holds
SK_Zombie01.fbx and textures/. It never saves anything outside
/Game/Zombies/Zombie01, so the shared mannequin assets stay untouched.
"""
import os
import unreal

SOURCE = os.environ["ZOMBIE01_SOURCE"]
DEST = "/Game/Zombies/Zombie01"
MANNEQUIN = "/Game/Characters/Mannequins"
assets = unreal.EditorAssetLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()
materials = unreal.MaterialEditingLibrary


def run_import(path, name, options=None):
    task = unreal.AssetImportTask()
    task.filename = path
    task.destination_path = DEST
    task.destination_name = name
    task.automated = True
    task.replace_existing = True
    task.save = False
    if options:
        task.options = options
    tools.import_asset_tasks([task])
    asset = assets.load_asset(f"{DEST}/{name}")
    if not asset:
        raise RuntimeError(f"Import failed: {path}")
    return asset


def import_texture(part, kind):
    name = f"T_Zombie01_{part}_{kind}"
    texture = run_import(os.path.join(SOURCE, "textures", name + ".png"), name)
    texture.set_editor_property("srgb", kind == "BaseColor")
    texture.set_editor_property("compression_settings", {
        "BaseColor": unreal.TextureCompressionSettings.TC_DEFAULT,
        "Normal": unreal.TextureCompressionSettings.TC_NORMALMAP,  # baked in DirectX (green down)
        "ORM": unreal.TextureCompressionSettings.TC_MASKS,
    }[kind])
    return texture


def build_material(part, two_sided):
    name = f"M_Zombie01_{part}"
    if assets.does_asset_exist(f"{DEST}/{name}"):
        # AZombieCharacter keeps these loaded, and clearing a loaded material crashes the editor.
        # To rebuild a material and its textures, delete the material asset first.
        return assets.load_asset(f"{DEST}/{name}")
    material = tools.create_asset(name, DEST, unreal.Material, unreal.MaterialFactoryNew())
    material.set_editor_property("two_sided", two_sided)
    materials.set_base_material_usage(material, unreal.MaterialUsage.MATUSAGE_SKELETAL_MESH)

    def sample(kind, sampler, y):
        node = materials.create_material_expression(material, unreal.MaterialExpressionTextureSample, -500, y)
        node.set_editor_property("texture", import_texture(part, kind))
        node.set_editor_property("sampler_type", sampler)
        return node

    types = unreal.MaterialSamplerType
    props = unreal.MaterialProperty
    materials.connect_material_property(sample("BaseColor", types.SAMPLERTYPE_COLOR, -300), "RGB", props.MP_BASE_COLOR)
    materials.connect_material_property(sample("Normal", types.SAMPLERTYPE_NORMAL, 300), "RGB", props.MP_NORMAL)
    orm = sample("ORM", types.SAMPLERTYPE_MASKS, 0)
    materials.connect_material_property(orm, "R", props.MP_AMBIENT_OCCLUSION)
    materials.connect_material_property(orm, "G", props.MP_ROUGHNESS)
    specular = materials.create_material_expression(material, unreal.MaterialExpressionConstant, -300, 200)
    specular.set_editor_property("r", 0.28)
    materials.connect_material_property(specular, "", props.MP_SPECULAR)
    materials.recompile_material(material)
    return material


def import_mesh():
    ui = unreal.FbxImportUI()
    ui.set_editor_property("automated_import_should_detect_type", False)
    ui.set_editor_property("mesh_type_to_import", unreal.FBXImportType.FBXIT_SKELETAL_MESH)
    ui.set_editor_property("import_as_skeletal", True)
    ui.set_editor_property("import_mesh", True)
    ui.set_editor_property("import_animations", False)
    ui.set_editor_property("import_materials", False)
    ui.set_editor_property("import_textures", False)
    ui.set_editor_property("create_physics_asset", False)
    ui.set_editor_property("skeleton", assets.load_asset(f"{MANNEQUIN}/Meshes/SK_Mannequin"))
    data = ui.get_editor_property("skeletal_mesh_import_data")
    data.set_editor_property("normal_import_method", unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS)
    data.set_editor_property("update_skeleton_reference_pose", False)
    data.set_editor_property("use_t0_as_ref_pose", False)
    return run_import(os.path.join(SOURCE, "SK_Zombie01.fbx"), "SK_Zombie01", ui)


skin = build_material("Skin", False)
outfit = build_material("Outfit", True)
mesh = import_mesh()
if mesh.get_editor_property("skeleton").get_path_name() != f"{MANNEQUIN}/Meshes/SK_Mannequin.SK_Mannequin":
    raise RuntimeError("SK_Zombie01 is not on the shared mannequin skeleton")
slots = mesh.get_editor_property("materials")
for slot in slots:
    label = str(slot.get_editor_property("material_slot_name"))
    slot.set_editor_property("material_interface", skin if "Skin" in label else outfit)
mesh.set_editor_property("materials", slots)
mesh.set_editor_property("physics_asset", assets.load_asset(f"{MANNEQUIN}/Rigs/PA_Mannequin"))
# Lighter versions for distance and groups.
unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem).regenerate_lod(mesh, 4, False, False)
if not assets.save_directory(DEST, only_if_is_dirty=True, recursive=True):
    raise RuntimeError("Could not save " + DEST)
unreal.log("ZOMBIE01 import complete")
