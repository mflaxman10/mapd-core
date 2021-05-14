/*
Utility functions for procedural symbol rendering (fastSymbols)

Marks/fastSymbolDefines.glsl must be included before this file
*/

void getShapeData(in uint shape_type,
                  in vec2 scale,
                  in float point_size,
                  in vec2 size,
                  out vec2 verts[MAX_SYMBOL_VERTS],
                  out int segment_count,
                  out int flags) {
  clamp(shape_type, 0, NUM_SYMBOL_TYPES-1);

  switch (shape_type) {
    case CIRCLE:
      flags = FLAG_CIRCLE;
      segment_count = 0;
      verts[0].x = (point_size + NUM_PAD_PIXELS) / size.x;
      verts[0].y = (point_size + NUM_PAD_PIXELS) / size.y;
      verts[1].x = size.x / (point_size + NUM_PAD_PIXELS);
      verts[1].y = size.y / (point_size + NUM_PAD_PIXELS);
      break;

    case SQUARE:
      flags = FLAG_XY_SYMMETRY;
      segment_count = 2;
      verts[0] = vec2(0.0, scale.y);
      verts[1] = vec2(scale.x, scale.y);
      verts[2] = vec2(scale.x, 0.0);
      break;

    case CROSS:
      flags = FLAG_XY_SYMMETRY | FLAG_ROBUST_INOUT_TEST;
      segment_count = 4;
      verts[0] = vec2(0.0, scale.y);
      verts[1] = vec2(0.3333 * scale.x, scale.y);
      verts[2] = vec2(0.3333 * scale.x, 0.3333 * scale.y);
      verts[3] = vec2(scale.x, 0.3333 * scale.y);
      verts[4] = vec2(scale.x, 0.0);
      break;

    case DIAMOND:
      flags = FLAG_XY_SYMMETRY;
      segment_count = 1;
      verts[0] = vec2(0.0, scale.y);
      verts[1] = vec2(scale.x, 0.0);
      break;

    case TRI_UP:
      flags = FLAG_TRIANGLE;
      segment_count = 3;
      verts[0] = vec2(0.0, scale.y);
      verts[1] = vec2(-scale.x, -scale.y);
      verts[2] = vec2(scale.x, -scale.y);
      verts[3] = vec2(0.0, scale.y);
      break;

    case TRI_DOWN:
      flags = FLAG_TRIANGLE;
      segment_count = 3;
      verts[0] = vec2(0.0, -scale.y);
      verts[1] = vec2(-scale.x, scale.y);
      verts[2] = vec2(scale.x, scale.y);
      verts[3] = vec2(0.0, -scale.y);
      break;

    case TRI_LEFT:
      flags = FLAG_TRIANGLE;
      segment_count = 3;
      verts[0] = vec2(-scale.x, 0.0);
      verts[1] = vec2(scale.x, -scale.y);
      verts[2] = vec2(scale.x, scale.y);
      verts[3] = vec2(-scale.x, 0.0);
      break;

    case TRI_RIGHT:
      flags = FLAG_TRIANGLE;
      segment_count = 3;
      verts[0] = vec2(scale.x, 0.0);
      verts[1] = vec2(-scale.x, scale.y);
      verts[2] = vec2(-scale.x, -scale.y);
      verts[3] = vec2(scale.x, 0.0);
      break;

    case HEX_HORIZ:
      flags = FLAG_XY_SYMMETRY;
      segment_count = 2;
      verts[0] = vec2(0.0, scale.y);
      verts[1] = vec2(scale.x, 0.5 * scale.y);
      verts[2] = vec2(scale.x, 0.0);
      break;

    case HEX_VERT:
      flags = FLAG_XY_SYMMETRY;
      segment_count = 2;
      verts[0] = vec2(0.0, scale.y);
      verts[1] = vec2(0.5 * scale.x, scale.y);
      verts[2] = vec2(scale.x, 0.0);
      break;

    case WEDGE:
      flags = FLAG_TRIANGLE;
      segment_count = 3;
      verts[0] = vec2(0.0, scale.y);
      verts[1] = vec2(-scale.x * 0.25, -scale.y);
      verts[2] = vec2(scale.x * 0.25, -scale.y);
      verts[3] = vec2(0.0, scale.y);
      break;

    case ARROW:
      flags = FLAG_X_SYMMETRY | FLAG_ROBUST_INOUT_TEST;
      segment_count = 4;
      verts[0] = vec2(0.0, scale.y);
      verts[1] = vec2(scale.x * 0.4, scale.y * 0.1);
      verts[2] = vec2(scale.x * 0.15, scale.y * 0.1);
      verts[3] = vec2(scale.x * 0.15, -scale.y);
      verts[4] = vec2(0.0, -scale.y);
  }
}
