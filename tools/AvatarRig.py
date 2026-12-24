import hashlib
import math
import unreal as u

def rig_for(mesh, yaw=math.pi):
    def log(x): u.log("LAB "+str(x))
    src=u.load_asset("/Game/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin")
    if not mesh or not src: raise RuntimeError("Missing avatar or sample mannequin")
    preview=u.SkeletalMeshComponent()
    preview.set_skeletal_mesh_asset(mesh)
    has=lambda name: preview.get_bone_index(name)>=0
    required=["J_Bip_C_Hips","J_Bip_C_Spine","J_Bip_C_Head"]+[
        f"J_Bip_{s}_{k}" for s in ("L","R") for k in ("UpperArm","LowerArm","Hand","UpperLeg","LowerLeg","Foot")]
    missing=[n for n in required if not has(n)]
    if missing: raise RuntimeError("Missing imported humanoid joints: "+", ".join(missing))
    root=preview.get_bone_name(0)
    spine=next(n for n in ("J_Bip_C_UpperChest","J_Bip_C_Chest","J_Bip_C_Spine") if has(n))
    folder="/Game/Private/Retarget/R"+hashlib.sha1(mesh.get_path_name().encode()).hexdigest()[:12]
    tools=u.AssetToolsHelpers.get_asset_tools()
    def asset(name, factory):
        path=folder+"/"+name
        if u.EditorAssetLibrary.does_asset_exist(path):
            return u.load_asset(path)
        return tools.create_asset(name,folder,None,factory())
    def save(obj):
        if not u.EditorAssetLibrary.save_loaded_asset(obj,False):
            raise RuntimeError("Could not save "+obj.get_name())
    def build(target):
        m=mesh if target else src
        obj=asset("IK_Avatar" if target else "IK_Source",u.IKRigDefinitionFactory)
        c=u.IKRigController.get_controller(obj)
        if c.get_skeletal_mesh() == m:
            return obj
        c.set_skeletal_mesh(m)
        comp=u.SkeletalMeshComponent()
        comp.set_skeletal_mesh_asset(m)
        def pick(a,b): return b if target else a
        c.set_retarget_root(pick("pelvis","J_Bip_C_Hips"))
        c.set_root_motion_bone(comp.get_bone_name(0))
        for i in reversed(range(c.get_num_solvers())): c.remove_solver(i)
        def chain(name,a,b,goal=""):
            if target and not (has(a) and has(b)): return
            c.add_retarget_chain(name,a,b,goal)
        chain("Spine",pick("spine_01","J_Bip_C_Spine"),pick("spine_05",spine))
        if not target or has("J_Bip_C_Neck"): chain("Neck",pick("neck_01","J_Bip_C_Neck"),pick("neck_02","J_Bip_C_Neck"))
        chain("Head",pick("head","J_Bip_C_Head"),pick("head","J_Bip_C_Head"))
        for side in ("Left","Right"):
            suffix="_"+side[0].lower()
            def bone(ue,vrm):return pick(ue+suffix,"J_Bip_"+side[0]+"_"+vrm)
            for label,start,end in [
                ("Clavicle",bone("clavicle","Shoulder"),bone("clavicle","Shoulder")),
                ("Arm",bone("upperarm","UpperArm"),bone("hand","Hand")),
                ("Leg",bone("thigh","UpperLeg"),bone("foot","Foot")),
                ("Toe",bone("ball","ToeBase"),bone("ball","ToeBase"))]:
                goal=""
                if label in ("Leg","Arm"):
                    goal=side+label+"Goal"
                    c.add_new_goal(goal,end)
                    if target:
                        i=c.add_solver("/Script/IKRig.IKRigLimbSolver")
                        if i<0: raise RuntimeError("Limb solver unavailable")
                        c.set_start_bone(start,i)
                        c.connect_goal_to_solver(goal,i)
                        log((goal,i,c.get_solver_type(i),c.is_goal_connected_to_solver(goal,i)))
                chain(side+label,start,end,goal)
            for finger in ("Thumb","Index","Middle","Ring","Little"):
                stem="pinky" if finger=="Little" else finger.lower()
                chain(side+finger,bone(stem+"_01",finger+"1"),bone(stem+"_03",finger+"3"))
        return obj
    
    a=build(False)
    b=build(True)
    rt=asset("RTG_Companion",u.IKRetargetFactory)
    ctrl=u.IKRetargeterController.get_controller(rt)
    S,T=u.RetargetSourceOrTarget.SOURCE,u.RetargetSourceOrTarget.TARGET
    ctrl.remove_all_ops()
    ctrl.set_ik_rig(S,a)
    ctrl.set_ik_rig(T,b)
    ctrl.add_default_ops()
    ctrl.assign_ik_rig_to_all_ops(S,a)
    ctrl.assign_ik_rig_to_all_ops(T,b)
    ctrl.auto_map_chains(u.AutoMapChainType.EXACT,True)
    log([str(ctrl.get_op_name(i)) for i in range(ctrl.get_num_retarget_ops())])
    log(ctrl.get_chain_map())
    ctrl.reset_retarget_pose(ctrl.get_current_retarget_pose_name(T),[],T)
    ctrl.set_rotation_offset_for_retarget_pose_bone(root,u.Quat(0,0,math.sin(yaw/2),math.cos(yaw/2)),T)
    bones=[]
    for side in ["L","R"]:
        bones += ["J_Bip_"+side+"_"+part for part in ["UpperArm","LowerArm","UpperLeg","LowerLeg"]]
    ctrl.auto_align_bones(bones,u.RetargetAutoAlignMethod.CHAIN_TO_CHAIN,T)
    log(ctrl.get_rotation_offset_for_retarget_pose_bone("J_Bip_L_UpperArm",T))
    log(ctrl.get_op_controller(2).get_settings())
    log(ctrl.get_rotation_offset_for_retarget_pose_bone(root,T))
    for x in (a,b,rt): save(x)
    
    return rt.get_path_name()
