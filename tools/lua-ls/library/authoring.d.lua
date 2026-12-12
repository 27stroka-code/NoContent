---@meta

---@class NC.WindowRect
---@field x? number
---@field y? number
---@field width? number
---@field height? number

---@class NC.WindowSpec : NC.WindowRect
---@field id string
---@field title string
---@field min_width? number
---@field min_height? number

---@class NC.WindowState : NC.WindowRect
---@field open boolean
---@field maximized boolean

---@class NC.WidgetSpec : NC.WindowRect
---@field id string
---@field kind? "label"|"button"|"input"|"editor"
---@field text? string
---@field enabled? boolean
---@field selected? boolean
---@field tone? string

---@class NC.WidgetState
---@field text string
---@field kind string
---@field caret integer

---@class NC.Tool
---@field id string
---@field title string
---@field icon string Short text or a path in textures/.
---@field window? string
---@field interaction? string

---@class NC.WorkspaceState
---@field active boolean
---@field dock_expanded boolean
---@field held NC.EntityId

---@class NC.Workspace
---@field window fun(spec: NC.WindowSpec): boolean?, string?
---@field open fun(id: string): boolean?, string?
---@field close fun(id: string): boolean?, string?
---@field destroy fun(id: string): boolean?, string?
---@field widget fun(window: string, spec: NC.WidgetSpec): boolean?, string?
---@field remove_widget fun(window: string, id: string): boolean?, string?
---@field get_widget fun(window: string, id: string): NC.WidgetState?, string?
---@field get_window fun(id: string): NC.WindowState?, string?
---@field tool fun(spec: NC.Tool): boolean?, string?
---@field remove_tool fun(id: string): boolean?, string?
---@field get_state fun(): NC.WorkspaceState?, string?
---@field register_interaction fun(id: string): boolean?, string?
---@field activate_interaction fun(id: string): boolean?, string?
---@field cursor_hit fun(): NC.Hit?, string?
---@field select fun(entity: NC.EntityId): boolean?, string?
---@field selected fun(): NC.EntityId?, string?
---@field grab fun(entity: NC.EntityId, nearby_owned?: boolean): boolean?, string?
---@field drop fun(): boolean?, string?

---@class NC.FileEntry
---@field name string
---@field kind "file"|"directory"|"blocked"
---@field size integer

---@class NC.Files
---@field root fun(): string?, string?
---@field list fun(path: string): NC.FileEntry[]?, string?
---@field read fun(path: string): string?, string? Text and revision, or nil and an error.
---@field write fun(path: string, text: string, expected_revision?: string): string?, string?
---@field mkdir fun(path: string): boolean?, string?
---@field rename fun(from: string, to: string): boolean?, string?
---@field remove fun(path: string): boolean?, string?

---@class NC.MaterialPhysics
---@field density? number kg/m³
---@field friction? number
---@field restitution? number
---@field hardness? number
---@field fracture_resistance? number
---@field breakable? boolean
---@field fracture_group? string

---@class NC.MaterialVisual
---@field base_color? number[]
---@field color_space? "linear"|"srgb"
---@field roughness? number
---@field metallic? number
---@field emissive_color? number[]
---@field emissive_strength? number
---@field opacity? number
---@field alpha_mode? "opaque"|"mask"|"blend"
---@field alpha_cutoff? number
---@field double_sided? boolean
---@field base_color_texture? string
---@field normal_map? string

---@class NC.MaterialSpec
---@field id string
---@field version? integer
---@field experimental_version? integer
---@field physics? NC.MaterialPhysics
---@field visual? NC.MaterialVisual
---@field metadata? table<string, string>

---@class NC.EntityMaterial : NC.MaterialSpec
---@field resolved_id string
---@field fallback boolean
---@field mass number
---@field volume number

---@class NC.Materials
---@field experimental_version integer
---@field register fun(spec: NC.MaterialSpec): boolean?, string?
---@field update fun(spec: NC.MaterialSpec): boolean?, string?
---@field get fun(id: string): NC.MaterialSpec?, string?
---@field list fun(): NC.MaterialSpec[]?, string?
---@field exists fun(id: string): boolean?, string?
---@field remove fun(id: string): boolean?, string?

---@class NC.EntityMaterials
---@field experimental_version integer
---@field set_material fun(entity: NC.EntityId, id: string, overrides?: table): boolean?, string?
---@field get_material fun(entity: NC.EntityId): NC.EntityMaterial?, string?
---@field set_material_overrides fun(entity: NC.EntityId, overrides: table): boolean?, string?
---@field clear_material fun(entity: NC.EntityId): boolean?, string?

---@class NC.PhysicsBody
---@field entity NC.EntityId
---@field motion NC.Motion
---@field mass number
---@field volume number
---@field position NC.Vec3
---@field center_of_mass NC.Vec3
---@field velocity NC.Vec3
---@field angular_velocity NC.Vec3
---@field rotation number[] Quaternion in w, x, y, z order.
---@field inverse_inertia number[]
---@field torque_work number
---@field energy_sample_dt number
---@field torque_work_available boolean

---@class NC.BodySpec
---@field prefab string
---@field position? number[]|NC.Vec3
---@field material? string

---@class NC.Physics
---@field experimental_version integer
---@field create_body fun(spec: NC.BodySpec): NC.EntityId?, string?
---@field get_body fun(entity: NC.EntityId): NC.PhysicsBody?, string?
---@field list_models fun(): table[]?, string?
---@field get_definition fun(id: string): table?, string?
---@field exists fun(id: string): boolean?, string?
---@field add_model fun(entity: NC.EntityId, id: string, params: table): integer?, string?
---@field get_model fun(handle: integer): table?, string?
---@field update_model fun(handle: integer, patch: table): boolean?, string?
---@field remove_model fun(handle: integer): boolean?, string?
---@field create_joint fun(spec: table): integer?, string?
---@field get_joint fun(handle: integer): table?, string?
---@field remove_joint fun(handle: integer): boolean?, string?
---@field apply_force fun(entity: NC.EntityId, vector: number[]|NC.Vec3, point?: number[]|NC.Vec3): boolean?, string?
---@field apply_impulse fun(entity: NC.EntityId, vector: number[]|NC.Vec3, point?: number[]|NC.Vec3): boolean?, string?
---@field apply_torque fun(entity: NC.EntityId, vector: number[]|NC.Vec3): boolean?, string?
---@field apply_angular_impulse fun(entity: NC.EntityId, vector: number[]|NC.Vec3): boolean?, string?
---@field query fun(spec: table): table[]?, string?
---@field diagnostics fun(): table?, string?

---@class NC.LightHandle
---@field id integer
---@field generation integer

---@class NC.Lighting
---@field experimental_version integer
---@field create fun(name: string, spec: table): NC.LightHandle?, string?
---@field get fun(handle: NC.LightHandle): table?, string?
---@field update fun(handle: NC.LightHandle, spec: table): boolean?, string?
---@field patch fun(handle: NC.LightHandle, changes: table): boolean?, string?
---@field remove fun(handle: NC.LightHandle): boolean?, string?
---@field capabilities fun(): table?, string?
---@field set_profile fun(profile: table): boolean?, string?
---@field get_profile fun(): table?, string?
---@field reset_profile fun(): boolean?, string?

---@alias NC.CameraMode "player"|"free"|"fixed"|"follow"

---@class NC.CameraSpec
---@field experimental_version 0
---@field mode NC.CameraMode
---@field body_control? boolean
---@field speed? number
---@field distance? number

---@class NC.CameraState
---@field mode NC.CameraMode
---@field owner string
---@field body_control boolean
---@field position NC.Vec3
---@field direction NC.Vec3

---@class NC.Camera
---@field experimental_version integer
---@field get_state fun(): NC.CameraState?, string?
---@field set_mode fun(spec: NC.CameraSpec): boolean?, string?

---@class NC.AxisOffsets
---@field x? number
---@field y? number
---@field z? number

---@class NC.AvatarPose
---@field experimental_version 0
---@field root? NC.AxisOffsets
---@field head? NC.AxisOffsets
---@field torso? NC.AxisOffsets
---@field left_arm? NC.AxisOffsets
---@field right_arm? NC.AxisOffsets
---@field local_offset? NC.AxisOffsets
---@field weight? number
---@field torso_base_pivot? number
---@field body_yaw? number
---@field head_pitch_weight? number

---@class NC.Avatar
---@field experimental_version integer
---@field set_pose fun(spec: NC.AvatarPose): boolean?, string?
---@field clear_pose fun(): boolean?, string?
