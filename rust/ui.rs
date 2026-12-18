//! Native toolbar labels. The owning note and its label share a UI thread.
#[repr(C)]
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Rect { left: i32, top: i32, right: i32, bottom: i32 }

#[repr(C)]
#[derive(Debug, PartialEq, Eq)]
pub struct Palette {
    // ARGB: background, surface, text, muted, border, accent, coral, active, pressed.
    colors: [u32; 9],
}

#[no_mangle]
pub extern "C" fn kapoy_palette(id: i32) -> Palette {
    let colors = match id {
        1 => [0xff101119, 0xff191b26, 0xfff5f1ec, 0xffbebfcf, 0xff303344, 0xffff9736, 0xffff6f49, 0xff412b41, 0xff533953],
        2 => [0xff000000, 0xff121212, 0xfff0f0f0, 0xffaaaaaa, 0xff343434, 0xff565656, 0xff3a3a3a, 0xff252525, 0xff363636],
        3 => [0xff142620, 0xff203a30, 0xffe7f5eb, 0xffa6c4b2, 0xff446252, 0xff317253, 0xff225c43, 0xff305345, 0xff3b6452],
        4 => [0xff132030, 0xff1e3043, 0xffe5f0ff, 0xffabc3e0, 0xff3d5875, 0xff3768a5, 0xff2a508b, 0xff2a435f, 0xff365676],
        5 => [0xfff2ebfa, 0xfffaf6ff, 0xff422f5e, 0xff6f5b8c, 0xffd3c2e9, 0xff855db1, 0xff6a4695, 0xffdccdf0, 0xffccbae6],
        _ => [0xfff9f6ef, 0xfffffefc, 0xff372b24, 0xff817569, 0xffe5ddd2, 0xffff9736, 0xffff6f49, 0xffffefdb, 0xfff5e0c6],
    };
    Palette { colors }
}

fn px(logical: i64, dpi: u32) -> i64 {
    let scale = if (48..=768).contains(&dpi) { dpi } else { 96 };
    (logical * i64::from(scale) + 48) / 96
}

#[no_mangle]
pub extern "C" fn kapoy_hover_bounds(anchor: Rect, work: Rect, cx: i32, cy: i32, dpi: u32) -> Rect {
    let left = i64::from(work.left);
    let top = i64::from(work.top);
    let right = i64::from(work.right);
    let bottom = i64::from(work.bottom);
    let width = px(100,dpi).max(i64::from(cx)+px(26,dpi)).min((right-left).max(1));
    let height = px(30,dpi).max(i64::from(cy)+px(8,dpi)).min((bottom-top).max(1));
    let start = i64::from(anchor.left);
    let x = (start + (i64::from(anchor.right)-start-width)/2).max(left).min((right-width).max(left));
    let above = i64::from(anchor.top)-height-px(6,dpi);
    let y = if above < top { i64::from(anchor.bottom)+px(6,dpi) } else { above };
    let y = y.max(top).min((bottom-height).max(top));
    Rect { left:x as i32, top:y as i32, right:(x+width) as i32, bottom:(y+height) as i32 }
}

#[cfg(all(windows, not(test)))]
mod win32 {
    use super::{px, Rect};
    use core::ffi::c_void;
    use core::ptr::null_mut;
    type Handle = *mut c_void;
    const WM_DPICHANGED: u32 = 0x02e0;
    const WM_PAINT: u32 = 0x000f;
    const WM_ERASEBKGND: u32 = 0x0014;
    const WM_NCHITTEST: u32 = 0x0084;
    const WM_MOUSEACTIVATE: u32 = 0x0021;

    extern "system" {
        fn CreateWindowExW(ex: u32, class: *const u16, title: *const u16, style: u32,
            x:i32, y:i32, width:i32, height:i32, owner:Handle, menu:Handle,
            instance:Handle, param:Handle) -> Handle;
        fn DefWindowProcW(w:Handle, msg:u32, wp:usize, lp:isize) -> isize;
        fn ShowWindow(w:Handle, command:i32) -> i32;
        fn IsWindowVisible(w:Handle) -> i32;
        fn SetWindowRgn(w:Handle, region:Handle, redraw:i32) -> i32;
        fn CreateRoundRectRgn(x:i32,y:i32,right:i32,bottom:i32,rx:i32,ry:i32) -> Handle;
        fn DeleteObject(object:Handle) -> i32;
        fn SetWindowPos(w:Handle, after:Handle, x:i32,y:i32,cx:i32,cy:i32, flags:u32) -> i32;
        fn InvalidateRect(w:Handle, rect:*const Rect, erase:i32) -> i32;
    }
    extern "C" { fn kapoy_paint_label(w:Handle); }

    /// Safety: the owner and instance belong to this thread's host. The
    /// registered class name must be a live NUL-terminated UTF-16 string.
    #[no_mangle]
    pub unsafe extern "C" fn kapoy_create_label(owner:Handle, instance:Handle, class:*const u16) -> Handle {
        if owner.is_null() || instance.is_null() || class.is_null() { return null_mut(); }
        const TOOL_NOACTIVATE:u32 = 0x80 | 0x08000000;
        const POPUP:u32 = 0x80000000;
        unsafe { CreateWindowExW(TOOL_NOACTIVATE,class,core::ptr::null(),POPUP,
            0,0,100,30,owner,null_mut(),instance,null_mut()) }
    }

    /// Safety: the host supplies a live label and its measured screen bounds.
    #[no_mangle]
    pub unsafe extern "C" fn kapoy_show_label(w:Handle, bounds:Rect, dpi:u32) -> bool {
        let width = bounds.right.saturating_sub(bounds.left);
        let height = bounds.bottom.saturating_sub(bounds.top);
        if w.is_null() || width <= 0 || height <= 0 { return false; }
        let radius = px(8,dpi) as i32;
        unsafe {
            let region = CreateRoundRectRgn(0,0,width.saturating_add(1),height.saturating_add(1),radius,radius);
            // Windows takes ownership only when SetWindowRgn succeeds.
            if !region.is_null() && SetWindowRgn(w,region,0)==0 { DeleteObject(region); }
            let not_topmost = -2isize as Handle;
            if SetWindowPos(w,not_topmost,bounds.left,bounds.top,width,height,0x10|0x40)==0 {return false;}
            InvalidateRect(w,core::ptr::null(),0);
            IsWindowVisible(w)!=0
        }
    }

    /// Safety: registered by the host as the Win32 class procedure.
    #[no_mangle]
    pub unsafe extern "system" fn kapoy_label_proc(w:Handle,msg:u32,wp:usize,lp:isize) -> isize {
        unsafe {
            match msg {
                WM_DPICHANGED => { if IsWindowVisible(w)!=0 { ShowWindow(w,0); } 0 }
                WM_NCHITTEST => -1, // HTTRANSPARENT
                WM_MOUSEACTIVATE => 3, // MA_NOACTIVATE
                WM_ERASEBKGND => 1,
                WM_PAINT => { kapoy_paint_label(w); 0 }
                _ => DefWindowProcW(w,msg,wp,lp),
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn invalid_dpi_falls_back() {
        for dpi in [0, 47, 769, u32::MAX] { assert_eq!(px(13,dpi),13); }
        assert_eq!(px(13,144),20);
    }
    #[test]
    fn small_negative_monitor() {
        let work = Rect{left:-40,top:-20,right:0,bottom:0};
        assert_eq!(kapoy_hover_bounds(work,work,i32::MAX,i32::MAX,384),work);
    }
    #[test]
    fn themes_are_opaque_and_distinct() {
        for id in 0..6 {
            let palette=kapoy_palette(id);
            assert!(palette.colors.iter().all(|c| c>>24==255));
            assert_ne!(palette.colors[7],palette.colors[8]);
        }
        assert_eq!(kapoy_palette(-1),kapoy_palette(0));
        assert_eq!(kapoy_palette(6),kapoy_palette(0));
    }
}
