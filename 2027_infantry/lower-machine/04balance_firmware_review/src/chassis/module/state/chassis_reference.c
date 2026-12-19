#include "chassis_reference.h"

void chassis_reference_commit(chassis_reference_t *ref, chassis_posture_info_t *posture, uint8_t link_fresh)
{
    if (!link_fresh)
    {
        chassis_set_speed(ref, 0.0f, REF_LINK_HOLD);
        ref->yaw_rate_rad_s = 0.0f;
        ref->yaw_rate_owner = REF_LINK_HOLD;
    }
    /* 旧界面与波形仍读取这些镜像。闭环计算直接读取 ref。 */
    posture->foot_speed_set = ref->speed_m_s;
    posture->foot_distance_set = ref->distance_m;
    posture->target_distance_set = ref->hold_m;
    posture->yaw_ref_rad = ref->yaw_rad;
    posture->yaw_gyro_set = ref->yaw_rate_rad_s;
    posture->roll_angle_set = ref->roll_rad;
    posture->ideal_high = ref->height_m;
    posture->chassis_posture_L.leg_length_set = ref->left_m;
    posture->chassis_posture_R.leg_length_set = ref->right_m;
    posture->chassis_posture_L.leg_angle_set = ref->left_rad;
    posture->chassis_posture_R.leg_angle_set = ref->right_rad;
    posture->position_lock_flag = ref->lock;
    posture->position_lock_state = ref->lock_state;
    posture->yaw_lock_flag = ref->yaw_lock;
}
