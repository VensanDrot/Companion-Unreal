"""Generate a complete local profile before publishing the model to the desktop."""
from pathlib import Path
import hashlib
import re
import tempfile
import unreal as u
from AvatarRig import rig_for
from VrmProfile import unpack, prepare, facing, human, canonicalize, limb_helpers, omitted_root

library=u.EditorAssetLibrary
def asset(path):
    return u.load_asset(path) if library.does_asset_exist(path) else None

def import_vrm(raw,saved):
    doc,_=unpack(raw)
    version=b"armature-v2" if omitted_root(doc) is not None else b"automatic-v1"
    key=hashlib.sha256(version+raw).hexdigest()[:16]
    folder="/Game/Private/Life/V"+key
    profile=saved/("Motion_"+key+".txt")
    target=saved/("Rig_"+key+".txt")
    marker=saved/("Mesh_"+key+".txt")
    if marker.exists() and profile.exists() and target.exists():
        path=marker.read_text()
        if path.startswith(folder+"/") and asset(path) and asset(target.read_text()):
            # Older cache entries already have the correct skeleton. Upgrade
            # the small motion profile without rebaking meshes or materials.
            if b"VRMC_node_constraint" in raw:
                lines=profile.read_text(encoding="utf8").splitlines()
                if not any(s.startswith("K ") for s in lines):
                    roles=human(doc)
                    canonicalize(doc,roles)
                    helpers=list(limb_helpers(doc,roles))
                    if helpers: profile.write_text("\n".join(lines+helpers)+"\n",encoding="utf8")
            u.log("AUTO cached "+key)
            return path
    glb,lines=prepare(raw)
    yaw=facing(doc)
    mesh=asset(folder+"/Avatar/SkeletalMeshes/Avatar")
    if not mesh:
        with tempfile.TemporaryDirectory(dir=saved) as tmp:
            file=Path(tmp)/"Avatar.glb"
            file.write_bytes(glb)
            task=u.AssetImportTask()
            task.filename=str(file)
            task.destination_path=folder
            task.automated=True
            task.save=True
            u.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
            meshes=[obj for obj in task.get_objects() if isinstance(obj,u.SkeletalMesh)]
            if len(meshes)!=1: raise ValueError("Expected one humanoid mesh")
            mesh=meshes[0]
    u.log("AUTO "+mesh.get_path_name()+" "+str(mesh.get_all_morph_target_names()))
    path=rig_for(mesh,yaw)
    toon(mesh,folder,doc,lines)
    profile.write_text("\n".join(lines)+"\n",encoding="utf8")
    (saved/("Yaw_"+key+".txt")).write_text(str(yaw))
    target.write_text(path)
    marker.write_text(mesh.get_path_name())
    u.log("AUTO "+key+" rig="+path+" toon="+str(sum(x.startswith("M ") for x in lines)))
    return mesh.get_path_name()

def toon(mesh,folder,doc,lines):
    white=u.load_asset("/Engine/EngineResources/WhiteSquareTexture")
    defaults=dict(BaseColorTexture=white,EmissiveTexture=white,NormalTexture=u.load_asset("/Engine/EngineMaterials/DefaultNormal"))
    tools=u.AssetToolsHelpers.get_asset_tools()
    edit=u.MaterialEditingLibrary
    def make(name,kind,factory):
        return asset(folder+"/"+name) or tools.create_asset(name,folder,kind,factory())
    def save(o):
        if not library.save_loaded_asset(o,False): raise RuntimeError(o.get_name())
    def texture_set(m):
        return {str(p.parameter_info.name):p.parameter_value for p in m.material_interface.get_editor_property('texture_parameter_values')}
    def shader(kind):
        if asset(folder+"/M_Life"+kind): return asset(folder+"/M_Life"+kind)
        mat=make("M_Life"+kind,u.Material,u.MaterialFactoryNew)
        edit.delete_all_material_expressions(mat)
        alpha=kind=="Blend"
        prop=u.MaterialProperty
        mat.set_editor_property("blend_mode",u.BlendMode.BLEND_TRANSLUCENT if alpha else u.BlendMode.BLEND_MASKED)
        mat.set_editor_property("shading_model",u.MaterialShadingModel.MSM_UNLIT)
        mat.set_editor_property("two_sided",True)
        mat.set_editor_property("opacity_mask_clip_value",.5)
        for usage in [u.MaterialUsage.MATUSAGE_SKELETAL_MESH,u.MaterialUsage.MATUSAGE_MORPH_TARGETS]:
            edit.set_material_usage(mat,usage)
        def node(name,x=-900,y=0):
            return edit.create_material_expression(mat,getattr(u,"MaterialExpression"+name),x,y)
        def param(name,typ,y):
            e=node(typ,-900,y)
            e.set_editor_property("parameter_name",name)
            return e
        def tex(name,orig,y):
            e=param(name,"TextureSampleParameter2D",y)
            e.set_editor_property("texture",defaults[orig])
            if orig=="NormalTexture": e.set_editor_property("sampler_type",u.MaterialSamplerType.SAMPLERTYPE_NORMAL)
            return e
        def connect(a,output,b,name):
            if not edit.connect_material_expressions(a,output,b,name): raise RuntimeError("wire "+name)
        def result(e,slot,pin=""):
            if not edit.connect_material_property(e,pin,slot): raise RuntimeError("output "+str(slot))
        def custom(code,items,scalar=False):
            e=node("Custom",-400,600 if scalar else 0)
            e.set_editor_property("code",code)
            e.set_editor_property("output_type",u.CustomMaterialOutputType.CMOT_FLOAT1 if scalar else u.CustomMaterialOutputType.CMOT_FLOAT3)
            inputs=[]
            for name in items:
                k=u.CustomInput()
                k.set_editor_property("input_name",name)
                inputs.append(k)
            e.set_editor_property("inputs",inputs)
            for n,(src,pin) in items.items(): connect(src,pin,e,n)
            return e
        base=tex("Main","BaseColorTexture",-550)
        if kind=="Line":
            expand=node("Multiply",-310,200)
            connect(node("VertexNormalWS"),"",expand,"A")
            connect(param("Width","ScalarParameter",240),"",expand,"B")
            result(expand,prop.MP_WORLD_POSITION_OFFSET)
            mask=custom("return Alpha * saturate(-Side);",dict(Alpha=(base,"A"),Side=(node("TwoSidedSign"),"")),True)
            result(mask,prop.MP_OPACITY_MASK)
            result(param("Ink","VectorParameter",430),prop.MP_EMISSIVE_COLOR)
        else:
            result(base,prop.MP_OPACITY if alpha else prop.MP_OPACITY_MASK,"A")
            code="""
    float3 L = normalize(V + float3(-0.32,0.12,0.52));
    float shade = saturate((dot(normalize(N),L)-Ramp.x) / max(0.0001, (1-Ramp.x)*(1-Ramp.y)));
    float rim = pow(saturate(1-abs(dot(N,V))+Ramp.z),max(0.001,Ramp.w));
    return lerp(ShadeRGB * Shade, MainRGB * Tint,shade) + Glow * Emission + RimColor*rim;
    """
            normal=tex("NormalMap","NormalTexture",1150)
            # Transform tangents to world space for the stylized lighting.
            world=node("Transform",-590,1000)
            world.set_editor_property("transform_source_type",u.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_TANGENT)
            world.set_editor_property("transform_type",u.MaterialVectorCoordTransform.TRANSFORM_WORLD)
            connect(normal,"RGB",world,"")
            expr=custom(code,dict(ShadeRGB=(tex("ShadeMap","BaseColorTexture",-800),"RGB"),MainRGB=(base,"RGB"),N=(world,""),V=(node("CameraVectorWS",-900,650),""),
                Shade=(param("Shade","VectorParameter",-200),""),Tint=(param("Tint","VectorParameter",0),""),
                Glow=(tex("GlowMap","EmissiveTexture",780),"RGB"),Emission=(param("Emission","VectorParameter",350),""),
                Ramp=(param("Ramp","VectorParameter",510),"RGBA"),RimColor=(param("RimColor","VectorParameter",1560),"")))
            result(expr,prop.MP_EMISSIVE_COLOR)
        edit.recompile_material(mat)
        save(mat)
        return mat
    masters={}
    old=doc["extensions"].get("VRM",{}).get("materialProperties",[])
    paths=library.list_assets(folder,recursive=True)
    def embedded(texid):
        if texid is None or texid<0: return None
        image="LifeTex%04d"%doc["textures"][texid]["source"]
        return next((u.load_asset(p) for p in paths if image in p and "/Textures/" in p),None)
    for slot,section in enumerate(mesh.materials):
        match=re.search(r"Slot(\d+)",str(section.material_slot_name))
        if not match:
            u.log_warning("AUTO unrecognized slot "+str(section.material_slot_name))
            continue
        i=int(match[1])
        material=doc["materials"][i]
        v1=material.get("extensions",{}).get("VRMC_materials_mtoon")
        m=old[i] if i<len(old) else {}
        if v1 is None and m.get("shader")!="VRM/MToon": continue
        pbr=material.get("pbrMetallicRoughness",{})
        tint=pbr.get("baseColorFactor",[1]*4)
        black=[0,0,0,1]
        if v1 is not None:
            shade=v1.get("shadeColorFactor",[1]*3)
            emission=material.get("emissiveFactor",black)
            rim=v1.get("parametricRimColorFactor",black)
            ramp=[-v1.get("shadingShiftFactor",0),v1.get("shadingToonyFactor",.9),v1.get("parametricRimLiftFactor",0),v1.get("parametricRimFresnelPowerFactor",1)]
            width=100*v1.get("outlineWidthFactor",0) if v1.get("outlineWidthMode","none")!="none" else 0
            ink=v1.get("outlineColorFactor",black)
            blend=material.get("alphaMode")=="BLEND"
            shade_id=v1.get("shadeMultiplyTexture",{}).get("index")
        else:
            v=m.get("vectorProperties",{})
            f=m.get("floatProperties",{})
            shade=[max(x,0)**2.2 for x in v.get("_ShadeColor",[1]*4)]
            emission=v.get("_EmissionColor",black)
            rim=v.get("_RimColor",black)
            ramp=[f.get("_ShadeShift",0),f.get("_ShadeToony",.9),f.get("_RimLift",0),f.get("_RimFresnelPower",1)]
            width=f.get("_OutlineWidth",0) if f.get("_OutlineWidthMode") else 0
            ink=[max(x,0)**2.2 for x in v.get("_OutlineColor",black)]
            blend=f.get("_BlendMode") in (2,3)
            shade_id=m.get("textureProperties",{}).get("_ShadeTexture")
        textures=texture_set(section)
        base=textures.get("BaseColorTexture") or white
        for line in (False,True):
            if line and width<=0: continue
            kind="Line" if line else "Blend" if blend else "Cutout"
            if kind not in masters: masters[kind]=shader(kind)
            mi=make(("Ink" if line else "Toon")+str(slot),u.MaterialInstanceConstant,u.MaterialInstanceConstantFactoryNew)
            edit.set_material_instance_parent(mi,masters[kind])
            def vec(name,c):
                edit.set_material_instance_vector_parameter_value(mi,name,u.LinearColor(*(list(c)+[1])[:4]))
            def tex(name,t):
                if t: edit.set_material_instance_texture_parameter_value(mi,name,t)
            tex("Main",base)
            if line:
                vec("Ink",ink)
                edit.set_material_instance_scalar_parameter_value(mi,"Width",min(width,1.5))
            else:
                tex("ShadeMap",embedded(shade_id) or (white if v1 is not None else base))
                tex("NormalMap",textures.get("NormalTexture"))
                tex("GlowMap",textures.get("EmissiveTexture"))
                vec("Tint",tint)
                vec("Shade",shade)
                vec("Emission",emission)
                vec("RimColor",rim)
                vec("Ramp",ramp)
            edit.update_material_instance(mi)
            save(mi)
        lines.append(f"M {slot} {int(width>0)}")
