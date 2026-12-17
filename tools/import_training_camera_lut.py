"""Build local training-camera preview assets from the verified 32^3 RGB strip.

Run with the UE PythonScript commandlet. PGR_CAMERA3_RGB points to the raw
RGB24 stream in its stored row order, before any Unity preview-image flip.
"""
import hashlib
import os
from pathlib import Path
import struct
import zlib

import unreal as ue


ROOT = "/Game/LocalOnly/TrainingCamera3"
TEXTURE = "T_TrainingContrast2"
MATERIAL = "M_TrainingBattleLUT"
RGB_SHA256 = "54e3f5c5ba929bd8039a87efcd330248d34c57087557c5ce5adb5c889f909992"
WIDTH, HEIGHT = 1024, 32
LIB = ue.EditorAssetLibrary
EDIT = ue.MaterialEditingLibrary

# FightPostProcessSO00001Ebx, LUT-only path. Neither the camera exposure nor
# the scene alpha used by XBloom can be inferred from this SDR input.
SHADER = r"""// UE SDR pass input is sRGB. The original _LUT variant expects linear RGB.
float3 rgb = saturate(SceneValue.rgb);
float3 base = select(rgb <= .04045, rgb / 12.92, pow((rgb + .055) / 1.055, 2.4));

// The source shader uses the power branch even in the toe of the lookup.
float3 pos = max(1.055 * pow(base, 1.0 / 2.4) - .055, 0.0) * 31.0;
float2 uv = (float2(floor(pos.b) * 32.0 + pos.r, pos.g) + .5) / float2(1024, 32);
float3 lo = Texture2DSampleLevel(Table, TableSampler, uv, 0).rgb;
float3 hi = Texture2DSampleLevel(Table, TableSampler, uv + float2(1.0/32.0, 0), 0).rgb;
float3 q = lerp(lo, hi, frac(pos.b));
float3 graded = q * (q * (q * .305306017 + .682171106) + .0125228781);
float3 result = lerp(base, graded, .5);

return select(result <= .0031308, 12.92 * result, 1.055 * pow(result, 1.0/2.4) - .055);
"""


def png_chunk(tag, data):
    return (struct.pack(">I", len(data)) + tag + data
            + struct.pack(">I", zlib.crc32(tag + data)))


def prepare_strip():
    raw = Path(os.environ["PGR_CAMERA3_RGB"]).read_bytes()
    if len(raw) != WIDTH * HEIGHT * 3 or hashlib.sha256(raw).hexdigest() != RGB_SHA256:
        raise ValueError("Expected the original unflipped LUTAC_contrast2 RGB24 stream")
    directory = Path(ue.Paths.convert_relative_path_to_full(ue.Paths.project_saved_dir())) / "Camera3"
    directory.mkdir(parents=True, exist_ok=True)
    target = directory / (TEXTURE + ".png")
    stride = WIDTH * 3
    scanlines = b"".join(b"\0" + raw[i:i + stride] for i in range(0, len(raw), stride))
    header = struct.pack(">IIBBBBB", WIDTH, HEIGHT, 8, 2, 0, 0, 0)
    target.write_bytes(b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", header)
                       + png_chunk(b"IDAT", zlib.compress(scanlines)) + png_chunk(b"IEND", b""))
    return target


def import_strip(tools):
    task = ue.AssetImportTask()
    task.filename = str(prepare_strip())
    task.destination_path = ROOT
    task.destination_name = TEXTURE
    task.automated = True
    task.replace_existing = True
    task.save = False
    tools.import_asset_tasks([task])
    path = ROOT + "/" + TEXTURE
    texture = LIB.load_asset(path)
    if not texture or texture.get_path_name() not in task.imported_object_paths:
        raise RuntimeError("Could not import " + path)
    settings = {
        "lod_group": ue.TextureGroup.TEXTUREGROUP_UI,
        "srgb": False,
        "compression_settings": ue.TextureCompressionSettings.TC_EDITOR_ICON,
        "mip_gen_settings": ue.TextureMipGenSettings.TMGS_NO_MIPMAPS,
        "never_stream": True,
        "address_x": ue.TextureAddress.TA_CLAMP,
        "address_y": ue.TextureAddress.TA_CLAMP,
        "filter": ue.TextureFilter.TF_BILINEAR,
    }
    for key, value in settings.items():
        texture.set_editor_property(key, value)
    if not LIB.save_loaded_asset(texture, False):
        raise RuntimeError("Could not save " + path)
    return texture


def shader_input(name):
    pin = ue.CustomInput()
    pin.set_editor_property("input_name", name)
    return pin


def create_preview():
    tools = ue.AssetToolsHelpers.get_asset_tools()
    texture = import_strip(tools)
    path = ROOT + "/" + MATERIAL
    if LIB.does_asset_exist(path):
        mat = LIB.load_asset(path)
    else:
        mat = tools.create_asset(MATERIAL, ROOT, ue.Material, ue.MaterialFactoryNew())
    mat.set_editor_property("material_domain", ue.MaterialDomain.MD_POST_PROCESS)
    mat.set_editor_property("blendable_location", ue.BlendableLocation.BL_SCENE_COLOR_AFTER_TONEMAPPING)
    EDIT.delete_all_material_expressions(mat)

    scene = EDIT.create_material_expression(mat, ue.MaterialExpressionSceneTexture, -880, -120)
    scene.set_editor_property("scene_texture_id", ue.SceneTextureId.PPI_POST_PROCESS_INPUT0)
    table = EDIT.create_material_expression(mat, ue.MaterialExpressionTextureObject, -880, 175)
    table.set_editor_property("texture", texture)
    table.set_editor_property("sampler_type", ue.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    lookup = EDIT.create_material_expression(mat, ue.MaterialExpressionCustom, -405, 0)
    lookup.set_editor_property("description", "Camera 3 / LUTAC_contrast2 (50% linear)")
    lookup.set_editor_property("inputs", [shader_input("SceneValue"), shader_input("Table")])
    lookup.set_editor_property("output_type", ue.CustomMaterialOutputType.CMOT_FLOAT3)
    lookup.set_editor_property("code", SHADER)
    if not (EDIT.connect_material_expressions(scene, "Color", lookup, "SceneValue")
            and EDIT.connect_material_expressions(table, "", lookup, "Table")
            and EDIT.connect_material_property(lookup, "", ue.MaterialProperty.MP_EMISSIVE_COLOR)):
        raise RuntimeError("Could not connect the LUT material graph")
    EDIT.recompile_material(mat)
    if not LIB.save_loaded_asset(mat, False):
        raise RuntimeError("Could not save " + path)
    ue.log("Training camera 3 preview ready " + path)


if __name__ == "__main__":
    create_preview()
