"""Run in the UE editor Python commandlet to rebuild the checked-in material."""
from pathlib import Path

import unreal as ue


edit = ue.MaterialEditingLibrary
path = "/Game/Materials"
name = "M_Maze"
asset = f"{path}/{name}"


def node(kind, x, y, **properties):
    expression = edit.create_material_expression(material, kind, x, y)
    for key, value in properties.items():
        expression.set_editor_property(key, value)
    return expression


def connect(source, target, pin):
    if not edit.connect_material_expressions(source, "", target, pin):
        raise RuntimeError(f"Failed to connect {pin}")


code = Path(__file__).with_name("MazeSurface.hlsl").read_text(encoding="utf-8")
if ue.EditorAssetLibrary.does_asset_exist(asset):
    # Update the embedded shader in place. The actor can already reference this graph.
    material = ue.load_asset(asset)
    surface, = (expr for expr in ue.ObjectIterator(ue.MaterialExpressionCustom)
                if expr.get_outer() == material and expr.get_editor_property("description") == "Maze surfaces (cm)")
    surface.set_editor_property("code", code)
else:
    material = ue.AssetToolsHelpers.get_asset_tools().create_asset(
        name, path, ue.Material, ue.MaterialFactoryNew()
    )
    # Keep the shader self-contained. No external shader directory is needed at runtime.
    world = node(ue.MaterialExpressionWorldPosition, -1250, 0)
    origin = node(ue.MaterialExpressionVectorParameter, -1250, 240, parameter_name="MazeOrigin")
    position = node(ue.MaterialExpressionSubtract, -950, 0)
    connect(world, position, "A")
    connect(origin, position, "B")
    normal = node(ue.MaterialExpressionPixelNormalWS, -950, 300)
    pins = []
    for pin in ("P", "N"):
        entry = ue.CustomInput()
        entry.set_editor_property("input_name", pin)
        pins.append(entry)
    surface = node(
        ue.MaterialExpressionCustom, -700, 0,
        description="Maze surfaces (cm)",
        inputs=pins,
        output_type=ue.CustomMaterialOutputType.CMOT_FLOAT4,
        code=code,
    )
    connect(position, surface, "P")
    connect(normal, surface, "N")
    color = node(ue.MaterialExpressionComponentMask, -450, 0, r=True, g=True, b=True, a=False)
    fill = node(ue.MaterialExpressionComponentMask, -450, 250, r=False, g=False, b=False, a=True)
    connect(surface, color, "")
    connect(surface, fill, "")
    emission = node(ue.MaterialExpressionMultiply, -230, 250)
    connect(color, emission, "A")
    connect(fill, emission, "B")
    roughness = node(ue.MaterialExpressionConstant, -230, 100, r=0.63)
    for source, prop in (
        (color, ue.MaterialProperty.MP_BASE_COLOR),
        (emission, ue.MaterialProperty.MP_EMISSIVE_COLOR),
        (roughness, ue.MaterialProperty.MP_ROUGHNESS),
    ):
        if not edit.connect_material_property(source, "", prop):
            raise RuntimeError(f"Failed to connect {prop}")

# Add missing pins when upgrading an existing graph. Preserve the position and normal links.
pins = list(surface.get_editor_property("inputs"))
for index, (pin, parameter, default) in enumerate((
    ("Dimensions", "MazeDimensions", (200, 300, 64)),
    ("Fixture", "MazeFixture", (6, 0, 0)),
    ("LampColor", "MazeLampColor", (1, 0.82, 0.56)),
)):
    if any(str(entry.get_editor_property("input_name")) == pin for entry in pins):
        continue
    entry = ue.CustomInput()
    entry.set_editor_property("input_name", pin)
    pins.append(entry)
    surface.set_editor_property("inputs", pins)
    value = node(ue.MaterialExpressionVectorParameter, -1100, 460 + index * 240,
                 parameter_name=parameter, default_value=ue.LinearColor(*default, 1))
    connect(value, surface, pin)
    pins = list(surface.get_editor_property("inputs"))

edit.set_material_usage(material, ue.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES)
edit.recompile_material(material)
if not ue.EditorAssetLibrary.save_loaded_asset(material, only_if_is_dirty=False):
    raise RuntimeError(f"Failed to save {asset}")
ue.log(f"Saved {asset}")
