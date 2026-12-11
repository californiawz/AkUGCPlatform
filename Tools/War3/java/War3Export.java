import com.hiveworkshop.wc3.mdl.Bitmap;
import com.hiveworkshop.wc3.mdl.EditableModel;
import com.hiveworkshop.wc3.mdl.Geoset;
import com.hiveworkshop.wc3.mdl.GeosetVertex;
import com.hiveworkshop.wc3.mdl.Material;
import com.hiveworkshop.wc3.mdl.Triangle;
import com.hiveworkshop.wc3.mdl.TVertex;

import javax.imageio.ImageIO;
import java.awt.image.BufferedImage;
import java.io.File;
import java.io.FileWriter;
import java.io.PrintWriter;
import java.lang.reflect.Method;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.List;

/**
 * Headless bridge to Retera Model Studio's own WC3 libraries (craft3data).
 *
 * It exists to act as a reference implementation next to the hand-written Python pipeline: the Java library is the one the
 * editor draws with, so if the vertex/triangle/UV counts disagree, the Python parser is what is wrong. It also converts
 * BLP to PNG through the bundled ImageIO plugin and dumps model metadata (sequences, bones, geoset materials) that the
 * Python side does not read yet.
 *
 * Usage: java -cp "lib/*;out" War3Export --mdx <file.mdx> --out <dir> [--png <file.blp> --pngout <dir>]
 */
public final class War3Export {

    public static void main(String[] args) throws Exception {
        String mdx = null;
        String out = null;
        String png = null;
        String pngOut = null;
        String mdl = null;
        String mdlOut = null;
        for (int i = 0; i + 1 < args.length; i += 2) {
            switch (args[i]) {
                case "--mdx": mdx = args[i + 1]; break;
                case "--out": out = args[i + 1]; break;
                case "--png": png = args[i + 1]; break;
                case "--pngout": pngOut = args[i + 1]; break;
                case "--mdl": mdl = args[i + 1]; break;
                case "--mdlout": mdlOut = args[i + 1]; break;
                default: break;
            }
        }
        if (png != null) {
            convertPng(png, pngOut == null ? "." : pngOut);
            return;
        }
        if (mdl != null) {
            exportMdl(new File(mdl), mdlOut == null ? mdl + ".mdl" : mdlOut);
            return;
        }
        if (mdx == null || out == null) {
            System.out.println("usage: War3Export --mdx <file.mdx> --out <dir> [--png <file.blp> --pngout <dir>] "
                + "[--mdl <file.mdx> --mdlout <file.mdl>]");
            return;
        }
        new File(out).mkdirs();
        exportModel(new File(mdx), new File(out));
    }

    /**
     * Saves the model as MDL text. The text form carries everything the binary does - bones, hierarchy, pivot points,
     * vertex groups and every animation track - which is what a glTF exporter needs and what makes the data inspectable
     * without an MDX parser on the other side.
     */
    private static void exportMdl(File mdx, String targetPath) throws Exception {
        byte[] bytes = Files.readAllBytes(mdx.toPath());
        com.hiveworkshop.rms.parsers.mdlx.MdlxModel model = new com.hiveworkshop.rms.parsers.mdlx.MdlxModel();
        com.hiveworkshop.rms.parsers.mdlx.MdxLoadSave.loadMdx(model, java.nio.ByteBuffer.wrap(bytes));
        java.nio.ByteBuffer saved = com.hiveworkshop.rms.parsers.mdlx.MdlLoadSave.saveMdl(model);
        byte[] payload = new byte[saved.remaining()];
        saved.get(payload);
        Files.write(Paths.get(targetPath), payload);
        System.out.println(String.format(java.util.Locale.ROOT, "mdl %s: %d bones, %d sequences, %d geosets, %d bytes",
                new File(targetPath).getName(), model.bones == null ? 0 : model.bones.size(),
                model.sequences == null ? 0 : model.sequences.size(),
                model.geosets == null ? 0 : model.geosets.size(), payload.length));
    }

    private static void convertPng(String blpPath, String outDir) throws Exception {
        BufferedImage image = ImageIO.read(new File(blpPath));
        if (image == null) {
            System.out.println("decode failed: " + blpPath);
            return;
        }
        new File(outDir).mkdirs();
        String name = new File(blpPath).getName();
        File target = new File(outDir, name.replaceAll("(?i)\\.blp$", ".png"));
        ImageIO.write(image, "png", target);
        System.out.println("png " + target.getName() + " " + image.getWidth() + "x" + image.getHeight());
    }

    private static void exportModel(File mdx, File outDir) throws Exception {
        EditableModel model = EditableModel.read(mdx);
        List<Geoset> geosets = model.getGeosets();
        List<Material> materials = model.getMaterials();
        List<Bitmap> textures = model.getTextures();

        String stem = mdx.getName().replaceAll("(?i)\\.mdx$", "");
        File objFile = new File(outDir, stem + ".obj");
        File mtlFile = new File(outDir, stem + ".mtl");
        File metaFile = new File(outDir, stem + ".meta.json");

        int totalVerts = 0;
        int totalTris = 0;
        List<String> materialsUsed = new ArrayList<>();
        List<String> metaGeosets = new ArrayList<>();

        try (PrintWriter obj = new PrintWriter(new FileWriter(objFile))) {
            obj.println("# exported by Retera craft3data bridge");
            obj.println("mtllib " + mtlFile.getName());
            obj.println("o " + stem);
            int vertexBase = 1;
            int uvBase = 1;
            for (int g = 0; g < geosets.size(); g++) {
                Geoset geoset = geosets.get(g);
                int materialId = readMaterialId(geoset);
                String texturePath = "";
                if (materialId >= 0 && materialId < materials.size()) {
                    Material material = materials.get(materialId);
                    if (material.firstLayer() != null && material.firstLayer().firstTexture() != null) {
                        Bitmap bitmap = material.firstLayer().firstTexture();
                        texturePath = bitmap.getPath() == null ? "" : bitmap.getPath().replace('\\', '/');
                    }
                }
                String materialName = stem + "_g" + g;
                materialsUsed.add(materialName + "\t" + texturePath);
                if (g == 0) {
                    obj.println("g " + stem);
                }
                obj.println("usemtl " + materialName);

                int vertexCount = geoset.numVerteces();
                for (int v = 0; v < vertexCount; v++) {
                    GeosetVertex vertex = geoset.getVertex(v);
                    // MDX is Z-up; OBJ is Y-up.
                    obj.println(String.format(java.util.Locale.ROOT, "v %.5f %.5f %.5f", vertex.x, vertex.z, vertex.y));
                }
                int uvCount = geoset.numUVLayers() > 0 ? geoset.getUVLayer(0).numTVerteces() : 0;
                for (int t = 0; t < uvCount; t++) {
                    TVertex tvert = geoset.getUVLayer(0).getTVertex(t);
                    obj.println(String.format(java.util.Locale.ROOT, "vt %.5f %.5f", tvert.x, 1.0 - tvert.y));
                }
                int triCount = geoset.numTriangles();
                for (int t = 0; t < triCount; t++) {
                    Triangle triangle = geoset.getTriangle(t);
                    int a = geoset.getVertexId(triangle.get(0));
                    int b = geoset.getVertexId(triangle.get(1));
                    int c = geoset.getVertexId(triangle.get(2));
                    if (a < 0 || b < 0 || c < 0) {
                        continue;
                    }
                    boolean hasUv = uvCount == vertexCount;
                    if (hasUv) {
                        // MDX winding is clockwise from outside; reverse for OBJ.
                        obj.println(String.format(java.util.Locale.ROOT, "f %d/%d %d/%d %d/%d",
                                a + vertexBase, a + uvBase, c + vertexBase, c + uvBase, b + vertexBase, b + uvBase));
                    } else {
                        obj.println(String.format(java.util.Locale.ROOT, "f %d %d %d",
                                a + vertexBase, c + vertexBase, b + vertexBase));
                    }
                }
                vertexBase += vertexCount;
                uvBase += uvCount;
                totalVerts += vertexCount;
                totalTris += triCount;
                metaGeosets.add(String.format(java.util.Locale.ROOT,
                        "{\"index\":%d,\"verts\":%d,\"tris\":%d,\"uvLayers\":%d,\"material\":%d,\"texture\":\"%s\"}",
                        g, vertexCount, triCount, geoset.numUVLayers(), materialId, texturePath.replace("\"", "\\\"")));
            }
        }

        try (PrintWriter mtl = new PrintWriter(new FileWriter(mtlFile))) {
            for (String entry : materialsUsed) {
                String[] parts = entry.split("\t", -1);
                mtl.println("newmtl " + parts[0]);
                mtl.println("Kd 0.8 0.8 0.8");
                if (parts.length > 1 && !parts[1].isEmpty()) {
                    String png = parts[1].replaceAll("(?i)\\.blp$", ".png");
                    mtl.println("map_Kd tex/" + new File(png).getName());
                }
                mtl.println();
            }
        }

        StringBuilder meta = new StringBuilder();
        meta.append("{\n  \"source\": \"").append(mdx.getName().replace("\\", "\\\\")).append("\",\n");
        meta.append("  \"verts\": ").append(totalVerts).append(",\n");
        meta.append("  \"tris\": ").append(totalTris).append(",\n");
        meta.append("  \"geosets\": ").append(metaGeosets).append(",\n");
        meta.append("  \"textures\": [");
        for (int i = 0; i < textures.size(); i++) {
            Bitmap bitmap = textures.get(i);
            meta.append("{\"path\": \"").append(bitmap.getPath() == null ? "" : bitmap.getPath().replace("\\", "\\\\"))
                .append("\", \"replaceable\": ").append(bitmap.getReplaceableId()).append("}");
            if (i + 1 < textures.size()) {
                meta.append(", ");
            }
        }
        meta.append("],\n  \"sequences\": [");
        try {
            Method getAnimCount = model.getClass().getMethod("getAnimsSize");
            int count = (int) getAnimCount.invoke(model);
            for (int i = 0; i < count; i++) {
                com.hiveworkshop.wc3.mdl.Animation animation = model.getAnim(i);
                meta.append(String.format(java.util.Locale.ROOT, "{\"index\":%d,\"name\":\"%s\",\"start\":%d,\"end\":%d}",
                        i, animation.getName() == null ? "" : animation.getName().replace("\"", "\\\""),
                        animation.getStart(), animation.getEnd()));
                if (i + 1 < count) {
                    meta.append(", ");
                }
            }
        } catch (Exception error) {
            meta.append("{\"error\": \"").append(String.valueOf(error).replace("\"", "\\\"")).append("\"}");
        }
        meta.append("]\n}\n");
        Files.write(Paths.get(metaFile.getPath()), meta.toString().getBytes("UTF-8"));

        System.out.println(String.format(java.util.Locale.ROOT, "%s: %d verts, %d tris, %d geosets",
                stem, totalVerts, totalTris, geosets.size()));
    }

    private static int readMaterialId(Geoset geoset) {
        String[] candidates = {"getMaterialId", "getMaterialID", "getMaterial"};
        for (String name : candidates) {
            try {
                Method method = geoset.getClass().getMethod(name);
                Object value = method.invoke(geoset);
                if (value instanceof Integer) {
                    return (Integer) value;
                }
                if (value instanceof Material) {
                    return -1;
                }
            } catch (Exception ignored) {
                // fall through to the next candidate
            }
        }
        return -1;
    }
}
