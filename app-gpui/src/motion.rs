//! MetalSharp's motion: short transitions that decelerate into place (ease-out quint), so panels, menus and the
//! hero's art arrive instead of snapping in. Low Performance Mode keeps everything still.
use gpui::{Animation, AnimationExt, AnyElement, ElementId, IntoElement, Styled, px, rgb};
use std::time::Duration;

/// How long an element takes to arrive.
pub const APPEAR: Duration = Duration::from_millis(240);
/// How long a picture takes to replace another (the hero's art).
pub const CROSSFADE: Duration = Duration::from_millis(320);

/// Fades `element` in as it rises `rise` points into place. A new `id` plays it again, so key it by what the
/// element shows (a tab, a game).
pub fn appear<E: IntoElement + Styled + 'static>(
    element: E,
    id: impl Into<ElementId>,
    rise: f32,
    reduced: bool,
) -> AnyElement {
    if reduced {
        return element.into_any_element();
    }
    element
        .with_animation(
            id,
            Animation::new(APPEAR).with_easing(gpui::ease_out_quint()),
            move |element, t| element.opacity(t).mt(px(rise * (1.0 - t))),
        )
        .into_any_element()
}

/// Fades `element` in where it stands.
pub fn fade<E: IntoElement + Styled + 'static>(
    element: E,
    id: impl Into<ElementId>,
    reduced: bool,
) -> AnyElement {
    if reduced {
        return element.into_any_element();
    }
    element
        .with_animation(
            id,
            Animation::new(CROSSFADE).with_easing(gpui::ease_out_quint()),
            |element, t| element.opacity(t),
        )
        .into_any_element()
}

static REDUCED: std::sync::atomic::AtomicBool = std::sync::atomic::AtomicBool::new(false);

/// Low Performance Mode, for the places that are not handed it
pub fn set_reduced(reduced: bool) {
    REDUCED.store(reduced, std::sync::atomic::Ordering::Relaxed);
}

pub fn reduced() -> bool {
    REDUCED.load(std::sync::atomic::Ordering::Relaxed)
}

/// Whether a text says that something is going on: it ends in an ellipsis
pub fn in_progress(text: &str) -> bool {
    let text = text.trim_end();
    text.ends_with('…') || text.ends_with("...")
}

/// One turn of the spinning logo.
pub const SPIN: Duration = Duration::from_millis(1100);

/// MetalSharp's mark, turning about its upright axis like a coin for as long as it is shown: something is loading.
/// Low Performance Mode shows it still.
pub fn spinner(id: impl Into<ElementId>, size: f32, color: u32, reduced: bool) -> AnyElement {
    let mark = gpui::svg()
        .path("metalsharp-mark.svg")
        .size(px(size))
        .flex_none()
        .text_color(rgb(color));
    if reduced {
        return mark.into_any_element();
    }
    mark.with_animation(id, Animation::new(SPIN).repeat(), |mark, t| {
        let width = (t * std::f32::consts::TAU).cos().abs().max(0.06);
        mark.with_transformation(gpui::Transformation::scale(gpui::size(width, 1.0)))
    })
    .into_any_element()
}

/// The spinning logo with what is going on beside it, for a place that waits for its content.
pub fn loading(
    id: impl Into<ElementId>,
    text: impl Into<gpui::SharedString>,
    size: f32,
    color: u32,
    reduced: bool,
) -> gpui::Div {
    use gpui::ParentElement as _;
    gpui::div()
        .flex()
        .items_center()
        .gap(px(size * 0.5))
        .child(spinner(id, size, color, reduced))
        .child(text.into())
}

#[cfg(test)]
mod tests {
    #[test]
    fn a_text_that_ends_in_an_ellipsis_is_in_progress() {
        assert!(super::in_progress("Installing Wine Steam…"));
        assert!(super::in_progress("Checking for updates... "));
        assert!(!super::in_progress("Launched Hades"));
        assert!(!super::in_progress("Settings… opened"));
    }
}
