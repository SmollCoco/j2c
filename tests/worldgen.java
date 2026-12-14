import java.util.Random;

public class WorldGen {
    static boolean classic = false;
    final static int TEXTURE_RES = 16;
    final static int WORLD_SIZE = 64;
    final static int WORLD_HEIGHT = 64;
    final static byte BLOCK_AIR = 0;
    final static byte BLOCK_GRASS = 1;
    final static byte BLOCK_DEFAULT_DIRT = 2;
    final static byte BLOCK_STONE = 4;
    final static byte BLOCK_BRICKS = 5;
    final static byte BLOCK_WOOD = 7;
    final static byte BLOCK_LEAVES = 8;
    final static int PERLIN_RES = 1024;
    static byte[][][] world = new byte[WORLD_SIZE][WORLD_HEIGHT][WORLD_SIZE];
    static int[] textureAtlas = new int[TEXTURE_RES * 3 * 16 * TEXTURE_RES];

    public static void main(String[] args) {
        new WorldGen().run();
    }

    float perlin_octaves = 4; // default to medium smooth
    float perlin_amp_falloff = 0.5f; // 50% reduction/octave
    int PERLIN_YWRAPB = 4;
    int PERLIN_YWRAP = 1 << PERLIN_YWRAPB;
    int PERLIN_ZWRAPB = 8;
    int PERLIN_ZWRAP = 1 << PERLIN_ZWRAPB;
    static float[] perlin = null;
    
    float scaled_cosine(float i) {
        return (float) (0.5f * (1.0f - Math.cos(i * Math.PI)));
    }
    
    float noise(float x, float y) { // stolen from Processing
        if (perlin == null) {
            Random r = new Random(18295169L);
            
            perlin = new float[PERLIN_RES + 1];
            for (int i = 0; i < PERLIN_RES + 1; i++) {
                perlin[i] = r.nextFloat();
            }
        }

        if (x < 0)
            x = -x;
        if (y < 0)
            y = -y;
        
        int xi = (int) x;
        int yi = (int) y;
        
        float xf = x - xi;
        float yf = y - yi;
        float rxf, ryf;

        float r = 0;
        float ampl = 0.5f;

        float n1, n2, n3;

        for (int i = 0; i < perlin_octaves; i++) {
            int of = xi + (yi << PERLIN_YWRAPB);
            
            rxf = scaled_cosine(xf);
            ryf = scaled_cosine(yf);
            
            n1 = perlin[of % PERLIN_RES];
            n1 += rxf * (perlin[(of + 1) % PERLIN_RES] - n1);
            n2 = perlin[(of + PERLIN_YWRAP) % PERLIN_RES];
            n2 += rxf * (perlin[(of + PERLIN_YWRAP + 1) % PERLIN_RES] - n2);
            n1 += ryf * (n2 - n1);

            of += PERLIN_ZWRAP;
            n2 = perlin[of % PERLIN_RES];
            n2 += rxf * (perlin[(of + 1) % PERLIN_RES] - n2);
            n3 = perlin[(of + PERLIN_YWRAP) % PERLIN_RES];
            n3 += rxf * (perlin[(of + PERLIN_YWRAP + 1) % PERLIN_RES] - n3);
            n2 += ryf * (n3 - n2);

            n1 += scaled_cosine(0) * (n2 - n1);

            r += n1 * ampl;
            ampl *= perlin_amp_falloff;
            xi <<= 1;
            xf *= 2;
            yi <<= 1;
            yf *= 2;

            if (xf >= 1.0) {
                xi++;
                xf--;
            }
            
            if (yf >= 1.0) {
                yi++;
                yf--;
            }
        }
        
        return r;
    }

    public static void fillBox(byte blockId, int x0, int y0, int z0,
            int x1, int y1, int z1, boolean replace)
    {
        for(int x = x0; x < x1; x++)
        {
            for(int y = y0; y < y1; y++)
            {
                for(int z = z0; z < z1; z++)
                {
                    if(!replace) {
                        if(world[x][y][z] != BLOCK_AIR)
                            continue;
                    }
                    
                    world[x][y][z] = blockId;
                }
            }
        }
    }
    

    void run() {
            Random rand = new Random(18295169L);
            
            // generate world
            
            float maxTerrainHeight = WORLD_HEIGHT / 2f;
            if(classic) {
                for (int x = WORLD_SIZE; x >= 0; x--) {
                    for(int y = 0; y < WORLD_HEIGHT; y++) {
                        for(int z = 0; z < WORLD_SIZE; z++) {
                            byte block;

                            if(y > maxTerrainHeight + rand.nextInt(8))
                                block = (byte) (rand.nextInt(8) + 1);
                            else
                                block = BLOCK_AIR;

                            if(x == WORLD_SIZE)
                                continue;

                            world[x][y][z] = block;
                        }
                    }
                }
            } else {
                float halfWorldSize = WORLD_SIZE / 2f;
                
                final int stoneDepth = 5;
                
                for (int x = 0; x < WORLD_SIZE; x++) {
                    for(int z = 0; z < WORLD_SIZE; z++) {    
                        int terrainHeight = Math.round(maxTerrainHeight + noise(x / halfWorldSize, z / halfWorldSize) * 10.0f);
                        
                        for(int y = terrainHeight; y < WORLD_HEIGHT; y++)
                        {
                            byte block;
                            
                            if(y > terrainHeight + stoneDepth)
                                block = BLOCK_STONE;
                            else if (y > terrainHeight)
                                block = 2; // dirt
                            else // (y == terrainHeight)
                                block = BLOCK_GRASS;

                            world[x][y][z] = block;
                        }
                    }
                }
                
                // populate trees
                for (int x = 4; x < WORLD_SIZE - 4; x += 8) {
                    for(int z = 4; z < WORLD_SIZE - 4; z += 8) {
                        if(rand.nextInt(4) == 0) // spawn tree
                        {
                            int treeX = x + (rand.nextInt(4) - 2);
                            int treeZ = z + (rand.nextInt(4) - 2);
                            
                            final int terrainHeight = Math.round(maxTerrainHeight + noise(treeX / halfWorldSize, treeZ / halfWorldSize) * 10.0f) - 1;
                            
                            int treeHeight = 4 + rand.nextInt(2); // min 4 max 5
                            
                            for(int y = terrainHeight; y >= terrainHeight - treeHeight; y--)
                            {
                                byte block = BLOCK_WOOD;
                                
                                world[treeX][y][treeZ] = block;
                            }
                            
                            // foliage
                            fillBox(BLOCK_LEAVES, treeX - 2, terrainHeight - treeHeight + 1, treeZ - 2, treeX + 3, terrainHeight - treeHeight + 3, treeZ + 3, false);
                            
                            // crown
                            fillBox(BLOCK_LEAVES, treeX - 1, terrainHeight - treeHeight - 1, treeZ - 1, treeX + 2, terrainHeight - treeHeight + 1, treeZ + 2, false);
                            
                            
                            int[] foliageXList = { treeX - 2, treeX - 2, treeX + 2, treeX + 2 };
                            int[] foliageZList = { treeZ - 2, treeZ + 2, treeZ + 2, treeZ - 2 };
                            
                            int[] crownXList = { treeX - 1, treeX - 1, treeX + 1, treeX + 1 };
                            int[] crownZList = { treeZ - 1, treeZ + 1, treeZ + 1, treeZ - 1 };
                            
                            for (int i = 0; i < 4; i++)
                            {
                                int foliageX = foliageXList[i];
                                int foliageZ = foliageZList[i];
                                
                                int foliageCut = rand.nextInt(10);
                                
                                switch(foliageCut) {
                                    case 0: // cut out top
                                        world[foliageX][terrainHeight - treeHeight + 1][foliageZ] = BLOCK_AIR;
                                        break;
                                    case 1: // cut out bottom
                                        world[foliageX][terrainHeight - treeHeight + 2][foliageZ] = BLOCK_AIR;
                                        break;
                                    case 2: // cut out both
                                        world[foliageX][terrainHeight - treeHeight + 1][foliageZ] = BLOCK_AIR;
                                        world[foliageX][terrainHeight - treeHeight + 2][foliageZ] = BLOCK_AIR;
                                        break;
                                    default: // do nothing
                                        break;
                                }
                                
                                
                                int crownX = crownXList[i];
                                int crownZ = crownZList[i];
                                
                                int crownCut = rand.nextInt(10);
                                
                                switch(crownCut) {
                                    case 0: // cut out both
                                        world[crownX][terrainHeight - treeHeight - 1][crownZ] = BLOCK_AIR;
                                        world[crownX][terrainHeight - treeHeight][crownZ] = BLOCK_AIR;
                                        break;
                                    default: // do nothing
                                        world[crownX][terrainHeight - treeHeight - 1][crownZ] = BLOCK_AIR;
                                        break;
                                }
                            }
                        }
                    }   
                }
            }
            
            // set random seed to generate textures
            rand.setSeed(151910774187927L);
            
            // procedually generates the 16x3 textureAtlas
            // gsd = grayscale detail
            for (int blockType = 1; blockType < 16; blockType++) {
                int gsd_tempA = 0xFF - rand.nextInt(0x60);

                for (int y = 0; y < TEXTURE_RES * 3; y++) {
                    for (int x = 0; x < TEXTURE_RES; x++) {
                        // gets executed per pixel/texel
                        
                        int gsd_final;
                        int tint;
                        
                        if(classic) {
                            if (blockType != BLOCK_STONE || rand.nextInt(3) == 0) // if the block type is stone, update the noise value less often to get a streched out look
                                gsd_tempA = 0xFF - rand.nextInt(0x60);

                            tint = 0x966C4A; // brown (dirt)
                            switch(blockType)
                            {
                                case BLOCK_STONE:
                                    tint = 0x7F7F7F; // grey
                                    break;
                                case BLOCK_GRASS:
                                    if (y < (x * x * 3 + x * 81 >> 2 & 0x3) + (float) (TEXTURE_RES * 1.125f)) // grass + grass edge
                                        tint = 0x6AAA40; // green
                                    else if (y < (x * x * 3 + x * 81 >> 2 & 0x3) + (float) (TEXTURE_RES * 1.1875f)) // grass edge shadow
                                        gsd_tempA = gsd_tempA * 2 / 3;
                                    break;
                                case BLOCK_WOOD:
                                    tint = 0x675231; // brown (bark)
                                    if(!(y >= TEXTURE_RES && y < TEXTURE_RES * 2) && // second row = stripes
                                            x > 0 && x < TEXTURE_RES - 1 &&
                                            ((y > 0 && y < TEXTURE_RES - 1) || (y > TEXTURE_RES * 2 && y < TEXTURE_RES * 3 - 1))) { // wood side area
                                        tint = 0xBC9862; // light brown

                                        // the following code repurposes 2 gsd variables making it a bit hard to read
                                        // but in short it gets the absulte distance from the tile's center in x and y direction 
                                        // finds the max of it
                                        // uses that to make the gray scale detail darker if the current pixel is part of an annual ring
                                        // and adds some noise as a finishig touch
                                        int woodCenter = TEXTURE_RES / 2 - 1;
                                        
                                        int dx = x - woodCenter;
                                        int dy = (y % TEXTURE_RES) - woodCenter;

                                        if (dx < 0)
                                            dx = 1 - dx;

                                        if (dy < 0)
                                            dy = 1 - dy;

                                        if (dy > dx)
                                            dx = dy;

                                        gsd_tempA = 196 - rand.nextInt(32) + dx % 3 * 32;
                                    } else if (rand.nextInt(2) == 0) {
                                        // make the gsd 50% brighter on random pixels of the bark
                                        // and 50% darker if x happens to be odd
                                        gsd_tempA = gsd_tempA * (150 - (x & 1) * 100) / 100;
                                    }
                                    break;
                                case BLOCK_BRICKS:
                                    tint = 0xB53A15; // red
                                    if ((x + y / 4 * 4) % 8 == 0 || y % 4 == 0) // gap between bricks
                                        tint = 0xBCAFA5; // reddish light grey
                                    break;
                            }

                            gsd_final = gsd_tempA;
                            if (y >= TEXTURE_RES * 2) // bottom side of the block
                                gsd_final /= 2; // make it darker, baked "shading"

                            if (blockType == BLOCK_LEAVES) {
                                tint = 0x50D937; // green
                                if (rand.nextInt(2) == 0) {
                                    tint = 0;
                                    gsd_final = 0xFF;
                                }
                            }
                        } else {
                            float pNoise = noise(x, y);

                            tint = 0x966C4A; // brown (dirt)
                            
                            gsd_tempA = (int) ((1 - pNoise * 0.5f) * 255);
                            switch(blockType) {
                                case BLOCK_STONE:
                                    tint = 0x7F7F7F; // grey
                                    gsd_tempA = (int)((0.75 + Math.round(Math.abs(noise(x * 0.5f, y * 2))) * 0.125f) * 255);
                                    break;
                                case BLOCK_GRASS:
                                    if(y < (((x * x * 3 + x * 81) / 2) % 4) + 18) // grass + grass edge
                                        tint = 0x7AFF40; //green
                                    else if (y < ( ((x * x * 3 + x * 81)/2) % 4) + 19)
                                        gsd_tempA = gsd_tempA * 1 / 3;
                                    break;
                                case BLOCK_WOOD:
                                    tint = 0x776644; // brown (bark)

                                    int woodCenter = TEXTURE_RES / 2 - 1;
                                    int dx = x - woodCenter;
                                    int dy = (y % TEXTURE_RES) - woodCenter;

                                    if (dx < 0)
                                        dx = 1 - dx;

                                    if (dy < 0)
                                        dy = 1 - dy;

                                    if (dy > dx)
                                        dx = dy;
                                    
                                    double distFromCenter = (Math.sqrt(dx * dx + dy * dy) * .25f + Math.max(dx, dy) * .75f);

                                    if(y < 16 || y > 32) { // top/bottom
                                        if (distFromCenter < TEXTURE_RES / 2) {
                                        tint = 0xCCAA77; // light brown

                                        gsd_tempA = 196 - (int)rand.nextInt(32) + dx % 3 * 32;
                                      } else if(dx > dy) {
                                        gsd_tempA = (int)(noise(y, x * .25f) * 255 * (180 - Math.sin(x * Math.PI) * 50) / 100);
                                      } else {
                                        gsd_tempA = (int)(noise(x, y * .25f) * 255 * (180 - Math.sin(x * Math.PI) * 50) / 100);
                                      }
                                    } else { // side texture
                                        gsd_tempA = (int)(noise(x, y * .25f) * 255 * (180 - Math.sin(x * Math.PI) * 50) / 100);
                                    }
                                    break;
                                case BLOCK_BRICKS:
                                    tint = 0x444444; // red

                                    float brickDX = Math.abs(x%8 - 4);
                                    float brickDY = Math.abs((y % 4) - 2) * 2;

                                    if(((int)y / 4) % 2 == 1)
                                      brickDX = Math.abs((x + 4) % 8 - 4);

                                    float d = (float) (Math.sqrt(brickDX * brickDX + brickDY * brickDY) * .5f + Math.max(brickDX, brickDY) * .5f);

                                    if (d > 4) // gap between bricks
                                        tint = 0xAAAAAA; // light grey
                                    break;
                            }

                            gsd_final = gsd_tempA;
                            
                            if(blockType == BLOCK_LEAVES)
                            {
                                tint = 0;

                                float dx = Math.abs(x % 4 - 2) * 2;
                                float dy = (y % 8) - 4;

                                if(((int) y / 8) % 2 == 1)
                                  dx = Math.abs((x + 2) % 4 - 2) * 2;

                                dx += pNoise;

                                float d = dx + Math.abs(dy);

                                if(dy < 0)
                                  d = (float) Math.sqrt(dx*dx + dy*dy);

                                if (d < 3.5f)
                                    tint = 0xFFCCDD;
                                else if (d < 4)
                                    tint = 0xCCAABB;
                            }
                        }
                        
                        // multiply tint by the grayscale detail
                        int col = ((tint & 0xFFFFFF) == 0 ? 0 : 0xFF)    << 24 |
                                  (tint >> 16 & 0xFF) * gsd_final / 0xFF << 16 |
                                  (tint >>  8 & 0xFF) * gsd_final / 0xFF <<  8 | 
                                  (tint       & 0xFF) * gsd_final / 0xFF;

                        // write pixel to the texture atlas
                        textureAtlas[x + y * TEXTURE_RES + blockType * (TEXTURE_RES * TEXTURE_RES) * 3] = col;
                    }
                }
            }
            

        long h = 0;
        int solid = 0;
        for (int x = 0; x < WORLD_SIZE; x++)
            for (int y = 0; y < WORLD_HEIGHT; y++)
                for (int z = 0; z < WORLD_SIZE; z++) {
                    h = h * 31 + world[x][y][z];
                    if (world[x][y][z] != 0) solid++;
                }
        System.out.println("world hash " + h + " solid " + solid);
        long t = 0;
        for (int i = 0; i < textureAtlas.length; i++) t = t * 31 + textureAtlas[i];
        System.out.println("texture hash " + t);
        System.out.println("noise " + noise(0.5f, 0.25f) + " " + noise(10, 3));
        for (int x = 0; x < WORLD_SIZE; x += 9) {
            int y = 0;
            while (y < WORLD_HEIGHT && world[x][y][20] == 0) y++;
            System.out.println("column " + x + " top " + y);
        }
    }
}
