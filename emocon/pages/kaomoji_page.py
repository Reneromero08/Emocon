"""Kaomoji tab page."""
from emocon.pages.text_page import TextGridPage


class KaomojiPage(TextGridPage):
    """Kaomoji picker page with scrollable category chip inner bar."""

    def __init__(
        self,
        panels,
        on_activate_text,
        on_hover=None,
        on_context_text=None,
        on_add_custom=None,
    ):
        super().__init__(
            kind="kaomoji",
            panels=panels,
            order_key="kaomoji_category_order",
            data_key="kaomoji",
            recent_default_key="kaomoji_recent_default",
            config_key="kaomoji_recent",
            css_class="emocon-kaocell",
            cols=3,
            cell_w=104,
            cell_h=30,
            col_space=6,
            row_space=6,
            margin_end=16,
            section_gap=16,
            on_activate_text=on_activate_text,
            on_hover=on_hover,
            on_context_text=on_context_text,
            on_add_custom=on_add_custom,
        )
