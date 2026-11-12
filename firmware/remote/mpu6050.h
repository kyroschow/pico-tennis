/**
 * Hunter Adams (vha3@cornell.edu)
 * 
 *
 */

#define ADDRESS 0x68
#define I2C_CHAN i2c0
#define SDA_PIN  8
#define SCL_PIN  9
#define I2C_BAUD_RATE 400000

// ################## BEGIN AI-GENERATED CODE ##################
// Full-scale ranges. The demo used +/-250 deg/s and +/-2 g, which a racket
// swing saturates within a few ms. Valid: gyro 250/500/1000/2000 deg/s,
// accel 2/4/8/16 g. mpu6050_read_raw() scales to these automatically.
#define GYRO_FS_DPS 2000
#define ACCEL_FS_G  16
#define GYRO_FS_SEL  ((GYRO_FS_DPS == 250) ? 0 : (GYRO_FS_DPS == 500) ? 1 : (GYRO_FS_DPS == 1000) ? 2 : 3)
#define ACCEL_FS_SEL ((ACCEL_FS_G == 2) ? 0 : (ACCEL_FS_G == 4) ? 1 : (ACCEL_FS_G == 8) ? 2 : 3)
// ################### END AI-GENERATED CODE ###################

// Fixed point data type
typedef signed int fix15 ;
#define multfix15(a,b) ((fix15)(((( signed long long)(a))*(( signed long long)(b)))>>16)) 
#define float2fix15(a) ((fix15)((a)*65536.0f)) // 2^16
#define fix2float15(a) ((float)(a)/65536.0f) 
#define int2fix15(a) ((a)<<16)
#define fix2int15(a) ((a)>>16)
#define divfix(a,b) ((fix15)(((( signed long long)(a) << 16 / (b)))))
// Parameter values
#define oneeightyoverpi 3754936
#define zeropt001 65
#define zeropt999 65470
#define zeropt01 655
#define zeropt99 64880
#define zeropt1 6553
#define zeropt9 58982

// VGA primitives - usable in main
void mpu6050_reset(void) ;
void mpu6050_read_raw(fix15 accel[3], fix15 gyro[3]) ;