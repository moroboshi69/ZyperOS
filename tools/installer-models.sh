#!/bin/sh
# The installer's handheld models (installer/ui/3d/models/<id>.glb), made from
# the site's (site/models/<id>.glb, written by tools/build-<id>-model.py) by
# gltfpack, which quantizes their geometry (KHR_mesh_quantization, which
# three.js reads itself) and merges repeated vertices: about 30% smaller in the
# installer, the same to the eye (no point moves more than 0.003% of the
# handheld's size). Node names, materials and every vertex attribute are kept,
# and texture coordinates stay floats (-vtf): quantized ones are undone only
# through a material's texture, and the "Screen" mesh gets its texture from
# pixel2.js, so it keeps its mapping.
#
#     GLTFPACK=/path/to/gltfpack tools/installer-models.sh
#
# gltfpack is meshoptimizer's (github.com/zeux/meshoptimizer/releases), 1.3.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
G=${GLTFPACK:-gltfpack}
"$G" -v 2>&1 | grep -q '^gltfpack 1\.3' || { echo "gltfpack 1.3 is needed (set GLTFPACK)" >&2; exit 1; }
for src in "$ROOT"/site/models/*.glb; do
	"$G" -i "$src" -o "$ROOT/installer/ui/3d/models/$(basename "$src")" -kn -km -kv -ke -vtf >/dev/null
done
