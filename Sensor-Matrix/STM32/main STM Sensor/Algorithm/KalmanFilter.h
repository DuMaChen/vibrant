#ifndef _KALMAN_FILTER_H
#define _KALMAN_FILTER_H

#include "mpu9250_typedef.h"

typedef struct {
    double Q_angle;
    double Q_bias;
    double R_measure;
    double angle;
    double bias;
    double P[2][2];
} Kalman_t;

extern Kalman_t KalmanX,KalmanY;
double Kalman_getAngle(Kalman_t *Kalman, double newAngle, double newRate, double dt);
void ICM45686_Kalman_UpdateAngles(uint32_t last_timestamp, IMU45686_DataTypedef *icm45686_data);
 
#endif

