import GLib from 'gi://GLib';
import Meta from 'gi://Meta';
import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
function dump(tag) {
    const wm = global.workspace_manager;
    console.log(`probe[${tag}]: workspaces=${wm.get_n_workspaces()} active=${wm.get_active_workspace_index()}`);
    const order = global.display.sort_windows_by_stacking(global.get_window_actors().map(a => a.meta_window));
    console.log(`probe[${tag}]: stacking bottom to top: ${order.map(w => `${w.get_title() || w.get_wm_class()}#${w.get_pid()}`).join(' < ')}`);
    for (const a of global.get_window_actors()) {
        const w = a.meta_window, r = w.get_frame_rect();
        const ws = w.get_workspace();
        console.log(`probe[${tag}]: win "${w.get_title()}" pid=${w.get_pid()} type=${w.get_window_type()} allws=${w.is_on_all_workspaces()} ws=${ws ? ws.index() : 'none'} ` +
            `layer=${w.get_layer?.()} rect=${r.x},${r.y} ${r.width}x${r.height} max=${w.maximized_horizontally}/${w.maximized_vertically} resize=${w.allows_resize()} move=${w.allows_move()} fs=${w.is_fullscreen()} visible=${a.visible} onactive=${w.located_on_workspace(wm.get_active_workspace())}`);
    }
}
export default class Probe extends Extension {
    enable() {
        const wm = global.workspace_manager;
        GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 6, () => { dump('t6'); wm.append_new_workspace(true, global.get_current_time()); return GLib.SOURCE_REMOVE; });
        GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 8, () => { wm.get_workspace_by_index(wm.get_n_workspaces() - 1).activate(global.get_current_time()); return GLib.SOURCE_REMOVE; });
        GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 10, () => { dump('t10 after switch'); return GLib.SOURCE_REMOVE; });
        GLib.timeout_add_seconds(GLib.PRIORITY_DEFAULT, 16, () => { dump('t16'); return GLib.SOURCE_REMOVE; });
    }
    disable() {}
}
