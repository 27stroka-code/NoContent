bl_info = {
    "name": "Physical Lab for NoContent",
    "author": "NoContent",
    "version": (0, 1, 0),
    "blender": (5, 0, 0),
    "location": "3D View > Sidebar > Physical Lab",
    "category": "Physics",
}

def register():
    from . import ui
    ui.register()


def unregister():
    from . import ui
    ui.unregister()
