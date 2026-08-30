#include <Arduino.h>
#include <Wire.h>
#include <U8g2lib.h>

// Screen Initialization (SSD1309 / SSD1306 128x64 I2C)
U8G2_SSD1306_128X64_NONAME_F_HW_I2C u8g2(U8G2_R0, /* reset=*/ U8X8_PIN_NONE);

// Pin Definitions for Controls
const int PIN_UP    = 3;
const int PIN_DOWN  = 5;
const int PIN_LEFT  = 2;
const int PIN_RIGHT = 4;
const int PIN_FIRE  = 10; // New Fire Button Pin

// Simple 8x8 Map (1 = Wall, 0 = Empty Space)
const int MAP_WIDTH = 11;
const int MAP_HEIGHT = 11;
const int mapGrid[MAP_HEIGHT][MAP_WIDTH] = {
  {1,1,1,1,1,1,1,1,1,1,1,},
  {1,0,0,0,0,0,0,0,0,0,1}, 
  {1,0,1,1,0,1,0,0,0,0,1},
  {1,0,1,0,0,1,0,1},
  {1,0,0,0,0,0,0,1},
  {1,0,1,0,1,1,0,1},
  {1,0,0,0,0,0,0,0,0,0,1},
  {1,1,1,1,1,1,1,1,1,1,1}
};

// Player Variables
float playerX = 1.5;     
float playerY = 1.5;     
float playerA = 0.0;     
const float FOV = 1.0;   
int playerHP = 100; // Real player health tracker


// Weapon State Variables
bool isFiring = false;
int fireFrame = 0;
int playerAmmo = 99;
int score = 0;

// Enemy Variables
float enemyX = 4.5;      // Enemy spawn X position
float enemyY = 4.5;      // Enemy spawn Y position
bool enemyAlive = true;
int enemyHP = 3;

// Z-Buffer array to make sure walls properly hide enemies behind them
float depthBuffer[128];

void setup() {
  Serial.begin(115200);
  Wire.begin(6, 7); 
  u8g2.begin();

  // Configure control pins with internal pull-ups
  pinMode(PIN_UP, INPUT_PULLUP);
  pinMode(PIN_DOWN, INPUT_PULLUP);
  pinMode(PIN_LEFT, INPUT_PULLUP);
  pinMode(PIN_RIGHT, INPUT_PULLUP);
  pinMode(PIN_FIRE, INPUT_PULLUP);
}

void loop() {
  // --- 1. HANDLE MOVEMENT INPUTS ---
  float moveSpeed = 0.04;
  float rotSpeed = 0.05;

  if (digitalRead(PIN_LEFT) == LOW)  playerA -= rotSpeed;
  if (digitalRead(PIN_RIGHT) == LOW) playerA += rotSpeed;
  
  if (digitalRead(PIN_UP) == LOW) {
    float nextX = playerX + cos(playerA) * moveSpeed;
    float nextY = playerY + sin(playerA) * moveSpeed;
    if (mapGrid[(int)playerY][(int)nextX] == 0) playerX = nextX;
    if (mapGrid[(int)nextY][(int)playerX] == 0) playerY = nextY;
  }
  if (digitalRead(PIN_DOWN) == LOW) {
    float nextX = playerX - cos(playerA) * moveSpeed;
    float nextY = playerY - sin(playerA) * moveSpeed;
    if (mapGrid[(int)playerY][(int)nextX] == 0) playerX = nextX;
    if (mapGrid[(int)nextY][(int)playerX] == 0) playerY = nextY;
  }

  // --- 2. HANDLE WEAPON FIRE LOGIC ---
  if (digitalRead(PIN_FIRE) == LOW && !isFiring && playerAmmo > 0) {
    isFiring = true;
    fireFrame = 0;
    playerAmmo--;
    
    // Check hitscan targeting for enemy if they are alive
    if (enemyAlive) {
      float vecX = enemyX - playerX;
      float vecY = enemyY - playerY;
      float angleToEnemy = atan2(vecY, vecX);
      float diffA = angleToEnemy - playerA;
      
      // Keep angles clamped within realistic viewing bounds
      while (diffA < -PI) diffA += 2 * PI;
      while (diffA > PI)  diffA -= 2 * PI;
      
      // If the enemy is centered in your view window when shooting
      if (abs(diffA) < 0.15) {
        float distToEnemy = sqrt(vecX*vecX + vecY*vecY);
        // Ensure a wall isn't blocking your bullet path
        if (distToEnemy < depthBuffer[64]) {
          enemyHP--;
          if (enemyHP <= 0) {
            enemyAlive = false;
            score += 100;
          }
        }
      }
    }
  }

  // Handle fire flash animation frames
  if (isFiring) {
    fireFrame++;
    if (fireFrame > 3) { // End flash after 3 loops
      isFiring = false;
    }
  }

  // Respawn enemy if dead and you step near its old spot (for gameplay continuity)
  if (!enemyAlive && abs(playerX - enemyX) < 1.0 && abs(playerY - enemyY) < 1.0) {
    enemyAlive = true;
    enemyHP = 3;
    enemyX = (playerX > 4.0) ? 1.5 : 5.5; // Toggle spawn room
    enemyY = (playerY > 4.0) ? 1.5 : 5.5;
  }

  u8g2.clearBuffer();

  // --- 3. RENDER 3D WALLS ---
  for (int x = 0; x < 128; x += 2) {
    float rayAngle = (playerA - FOV / 2.0) + ((float)x / 128.0) * FOV;
    float distanceToWall = 0.1;
    bool hitWall = false;

    float eyeX = cos(rayAngle);
    float eyeY = sin(rayAngle);

    while (!hitWall && distanceToWall < 12.0) {
      distanceToWall += 0.05;
      int testX = (int)(playerX + eyeX * distanceToWall);
      int testY = (int)(playerY + eyeY * distanceToWall);

      if (testX < 0 || testX >= MAP_WIDTH || testY < 0 || testY >= MAP_HEIGHT) {
        hitWall = true;
        distanceToWall = 12.0;
      } else if (mapGrid[testY][testX] > 0) {
        hitWall = true;
      }
    }

    float correctedDist = distanceToWall * cos(rayAngle - playerA);
    if (correctedDist < 0.2) correctedDist = 0.2;

    // Save distance values into buffer for sprite overlapping checks
    depthBuffer[x] = correctedDist;
    depthBuffer[x+1] = correctedDist;

    int wallHeight = (int)(48.0 / correctedDist);
    int wallCeiling = (48 - wallHeight) / 2;
    int wallFloor = wallCeiling + wallHeight;

    if (wallCeiling < 0) wallCeiling = 0;
    if (wallFloor > 48) wallFloor = 48;

    if (wallFloor > wallCeiling) {
      u8g2.drawVLine(x, wallCeiling, wallFloor - wallCeiling);
      u8g2.drawVLine(x + 1, wallCeiling, wallFloor - wallCeiling);
    }
  }

        // --- 4. RENDER 3D ENEMY SPRITE ---
  if (enemyAlive) {
    float spriteX = enemyX - playerX;
    float spriteY = enemyY - playerY;
    float distToEnemy = sqrt(spriteX * spriteX + spriteY * spriteY);

    // AI LOGIC: If you get too close to the black enemy, it bites you!
    if (distToEnemy < 1) {
      static unsigned long lastDamageTime = 0;
      if (millis() - lastDamageTime > 1000) { // Take 10 damage once per second
        playerHP -= 17;
        if (playerHP < 0) playerHP = 0;
        lastDamageTime = millis();
      }
    }

    // Rotate sprite coordinates relative to player viewing perspective
    float carX = spriteX * cos(playerA) + spriteY * sin(playerA);
    float carY = -spriteX * sin(playerA) + spriteY * cos(playerA);

    // If enemy is positioned out in front of the viewport camera
    if (carX > 0.2) {
      int spriteScreenX = (int)(64 + (carY / carX) * 64);
      int spriteHeight = (int)(40 / carX); // Scaled based on closeness
      if (spriteHeight > 48) spriteHeight = 48;

      int spriteTop = (48 - spriteHeight) / 2;
      int centerY = spriteTop + (spriteHeight / 2);
      
      // Only draw the sprite if its horizontal coordinate sits inside display boundaries
      if (spriteScreenX >= 0 && spriteScreenX < 128) {
        // Ensure wall isn't completely covering the sprite
        if (carX < depthBuffer[spriteScreenX]) {
          int radius = spriteHeight / 3;
          if (radius < 2) radius = 2;
          
          u8g2.setDrawColor(0); // Switch U8g2 to draw in SOLID BLACK
          u8g2.drawDisc(spriteScreenX, centerY, radius, U8G2_DRAW_ALL);
          u8g2.drawLine(spriteScreenX - radius, spriteTop, spriteScreenX, centerY);
          u8g2.drawLine(spriteScreenX + radius, spriteTop, spriteScreenX, centerY);
          
          u8g2.setDrawColor(1); // Switch back to SOLID WHITE
          u8g2.drawCircle(spriteScreenX, centerY, radius, U8G2_DRAW_ALL); // Outer ring
        }
      }
    }
  }

  // --- 5. RENDER THE WEAPON HUD OVERLAY ---
  if (isFiring) {
    u8g2.drawBox(54, 30, 20, 19); 
    u8g2.drawFrame(48, 20, 32, 10); 
  } else {
    u8g2.drawBox(60, 34, 8, 15);
    u8g2.drawBox(58, 42, 12, 7);
  }

  // --- 6. DRAW RETRO DATA BOX ---
  u8g2.drawHLine(0, 49, 128);
  u8g2.setFont(u8g2_font_u8glib_4_tf);
  
  // AMMO Display
  u8g2.setCursor(2, 60);
  u8g2.print("AMMO: "); u8g2.print(playerAmmo);
  
  // LIVE HEALTH Display
  u8g2.setCursor(46, 60);
  u8g2.print("HP: "); 
  if (playerHP <= 0) {
    u8g2.print("DEAD");
  } else {
    u8g2.print(playerHP); u8g2.print("%");
  }
  
  // SCORE Display
  u8g2.setCursor(90, 60);
  u8g2.print("SCORE: "); u8g2.print(score);

  // GAME OVER Overlay
  if (playerHP <= 0) {
    u8g2.setDrawColor(0);
    u8g2.drawBox(24, 15, 80, 20); // Clear middle area
    u8g2.setDrawColor(1);
    u8g2.drawFrame(24, 15, 80, 20);
    u8g2.setCursor(44, 27);
    u8g2.print("GAME OVER");
  }

  u8g2.sendBuffer();
}

