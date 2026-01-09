# -*- coding:utf-8 -*-
# pylint: disable=undefined-variable, invalid-name

# -----------------------------
# Options affecting formatting.
# -----------------------------
with section("format"):  # noqa: F821

  # How wide to allow formatted cmake files
  line_width = 80

  # How many spaces to tab for indent
  tab_size = 2

  # If true, separate flow control names from their parentheses with a space
  separate_ctrl_name_with_space = True

  # If true, separate function names from parentheses with a space
  separate_fn_name_with_space = False

  # If a statement is wrapped to more than one line, than dangle the closing
  # parenthesis on its own line.
  dangle_parens = True

with section("markup"):  # noqa: F821
  # If true, then the markup parser will be enabled.
  enable_markup = False
