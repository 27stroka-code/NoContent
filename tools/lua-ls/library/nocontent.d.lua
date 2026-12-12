---@meta

---@alias NC.EntityId integer
---@alias NC.Setting boolean|number|string
---@alias NC.Motion "static"|"dynamic"|"kinematic"
---@alias NC.Anchor "bottom_left"|"bottom_right"|"top_right"|"center"

---@class NC.Vec3
---@field x number
---@field y number
---@field z number

---@class NC.Quaternion
---@field w number
---@field x number
---@field y number
---@field z number

---@class NC.Color
---@field r number
---@field g number
---@field b number

---@class NC.Entity
---@field id NC.EntityId
---@field prefabId string
---@field position NC.Vec3
---@field velocity NC.Vec3
---@field angular_velocity NC.Vec3
---@field rotation NC.Quaternion
---@field color NC.Color
---@field motion NC.Motion
---@field dynamic boolean
---@field sleeping boolean
---@field grounded boolean
---@field mass number
---@field density number
---@field volume number
---@field health number

---@class NC.Spawnable
---@field id string
---@field label string
---@field motion NC.Motion
---@field dynamic boolean

---@class NC.EventData
---@field phase? "pressed"|"released"
---@field key? string
---@field prefab_id? string
---@field restored? boolean
---@field dt? number
---@field [string] NC.Setting|nil

---@class NC.Event
---@field name string
---@field entity? NC.EntityId
---@field other? NC.EntityId
---@field source string
---@field removed_id? NC.EntityId
---@field data NC.EventData

---@class NC.Action
---@field default_key string A–Z, 0–9 or F1–F12, subject to input permissions.
---@field consume? boolean
---@field enabled? boolean

---@class NC.Input
---@field register_action fun(name: string, options: NC.Action): string?, string?
---@field set_action_enabled fun(name: string, enabled: boolean): boolean?, string?

---@class NC.Events
---@field on fun(name: string, callback: fun(event: NC.Event)): integer?, string?
---@field off fun(token: integer): boolean?, string?
---@field declare fun(name: string, options?: { public: boolean }): string?, string?
---@field emit fun(name: string, data?: table<string, NC.Setting>): boolean?, string?

---@class NC.SessionState
---@field id string
---@field world_type "standard"|"custom"|"mod"
---@field world_preset string
---@field restored boolean
---@field render_distance_chunks? integer

---@class NC.Session
---@field version integer
---@field get_state fun(): NC.SessionState

---@class NC.Settings
---@field get fun(key: string): NC.Setting?, string?

---@class NC.PlayerState
---@field position NC.Vec3
---@field feet NC.Vec3
---@field world_feet NC.Vec3
---@field eye NC.Vec3
---@field direction NC.Vec3
---@field velocity NC.Vec3
---@field wish NC.Vec3
---@field bounds NC.Vec3
---@field wall_normal NC.Vec3
---@field grounded boolean
---@field crouched boolean
---@field sprint boolean
---@field jump boolean
---@field primary boolean
---@field secondary boolean
---@field cursor boolean
---@field mass number
---@field health number
---@field hard_damage number

---@class NC.Player
---@field get_state fun(): NC.PlayerState?, string?
---@field apply_impulse fun(x: number, y: number, z: number): boolean?, string?
---@field set_velocity fun(x: number, y: number, z: number): boolean?, string?
---@field teleport fun(x: number, y: number, z: number): boolean?, string?
---@field configure_motion fun(speed: number, ground_steering: number, air_steering: number): boolean?, string?
---@field reset_motion fun(): boolean?, string?

---@class NC.Hit
---@field hit boolean
---@field entity? NC.EntityId
---@field position NC.Vec3
---@field normal? NC.Vec3
---@field distance number

---@class NC.Heightfield
---@field x? number
---@field y? number
---@field z? number
---@field columns integer
---@field rows integer
---@field step? number
---@field heights number[] Row-major, X varies fastest.
---@field collision? boolean
---@field cast_shadows? boolean
---@field texture? string
---@field texture_repeat? number
---@field scatter_texture? string
---@field scatter_density? number
---@field scatter_shadows? boolean
---@field scatter_blade_depth? number
---@field ground_cover_density? number
---@field seed? integer
---@field scatter_falloff? { x: number, z: number, transition: number, bands: {radius: number, fraction: number}[] }

---@class NC.Region
---@field id string
---@field heightfield? NC.Heightfield
---@field boxes? table[]
---@field triangles? number[][]
---@field instances? table[]

---@class NC.Environment
---@field replace_room? boolean
---@field sky? boolean
---@field sun_preset? 0|1|2
---@field clouds? boolean
---@field ambient? number
---@field fog_r? number
---@field fog_g? number
---@field fog_b? number
---@field fog_start? number
---@field fog_end? number
---@field view_distance? number
---@field shadow_follow_radius? number
---@field sun_fill_falloff? boolean
---@field coordinate_x? number
---@field coordinate_z? number
---@field mesh_lod? boolean
---@field gi? table

---@class NC.World
---@field sky_version integer
---@field origin_version integer
---@field extension_version integer
---@field region_limit integer
---@field surface_version integer
---@field heightfield_version integer
---@field ground_cover_version integer
---@field scatter_falloff_version integer
---@field raycast fun(distance: number): NC.Hit?, string?
---@field raycast_direction fun(dx: number, dy: number, dz: number, distance: number): NC.Hit?, string?
---@field raycast_from fun(x: number, y: number, z: number, dx: number, dy: number, dz: number, distance: number, ignore?: NC.EntityId): NC.Hit?, string?
---@field query_radius fun(x: number, y: number, z: number, radius: number): NC.EntityId[]?, string?
---@field set_region fun(region: NC.Region): boolean?, string?
---@field remove_region fun(id: string): boolean?, string?
---@field set_environment fun(environment: NC.Environment): boolean?, string?
---@field reset_environment fun(): boolean?, string?
---@field shift_origin fun(dx: number, dy: number, dz: number): boolean?, string?

---@class NC.UI
---@field notify fun(message: string): boolean?, string?
---@field label fun(id: string, text: string, anchor: NC.Anchor, hold: number, fade: number): boolean?, string?

---@class NC.Diagnostics
---@field version integer
---@field log fun(level: "debug"|"info"|"warn"|"error", message: string): boolean?, string?
---@field set_context fun(context: string|nil): boolean?, string?

---@class NC.Callbacks
---@field on_load? fun()
---@field on_start? fun()
---@field on_update? fun(dt: number)
---@field on_fixed_update? fun(dt: number)
---@field on_save? fun()
---@field on_unload? fun()
---@field on_reload? fun(entities: NC.EntityId[]) Requires manifest hot_reload. Prepare Lua locals without mutating the world.
---@field on_action? fun(action: string)

---@class NC.API
---@field input NC.Input
---@field events NC.Events
---@field session NC.Session
---@field settings NC.Settings
---@field player NC.Player
---@field world NC.World
---@field ui NC.UI
---@field diagnostics NC.Diagnostics
---@field workspace NC.Workspace
---@field files NC.Files
---@field physics NC.Physics
---@field materials NC.Materials
---@field entity NC.EntityMaterials
---@field lighting NC.Lighting
---@field camera NC.Camera
---@field avatar NC.Avatar
nc = {}

---Spawn a registered prefab. Supply either no position or all three coordinates.
---@overload fun(prefab: string): NC.EntityId?, string?
---@param prefab string
---@param x number
---@param y number
---@param z number
---@return NC.EntityId? id
---@return string? error
function nc.spawn(prefab, x, y, z) end

---@param id NC.EntityId
---@return NC.Entity? entity
---@return string? error
function nc.get_entity(id) end

---@return NC.Spawnable[]
function nc.list_spawnables() end

---@param id NC.EntityId
---@return boolean? ok
---@return string? error
function nc.remove(id) end

---Teleport a movable entity and reset its linear and angular velocity.
---@param id NC.EntityId
---@param x number
---@param y number
---@param z number
---@return boolean? ok
---@return string? error
function nc.set_position(id, x, y, z) end

---@param id NC.EntityId
---@param r number 0–1
---@param g number 0–1
---@param b number 0–1
---@return boolean? ok
---@return string? error
function nc.set_color(id, r, g, b) end

---@param id NC.EntityId
---@param x number
---@param y number
---@param z number
---@return boolean? ok
---@return string? error
function nc.apply_impulse(id, x, y, z) end

---@param id NC.EntityId
---@param x number
---@param y number
---@param z number
---@return boolean? ok
---@return string? error
function nc.set_velocity(id, x, y, z) end

---@param id NC.EntityId
---@return boolean? ok
---@return string? error
function nc.wake(id) end

---@param id NC.EntityId
---@param amount number
---@return boolean? ok
---@return string? error
function nc.damage_entity(id, amount) end

---@param id NC.EntityId
---@param w number
---@param x number
---@param y number
---@param z number
---@return boolean? ok
---@return string? error
function nc.set_rotation(id, w, x, y, z) end
