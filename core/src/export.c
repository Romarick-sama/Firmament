/* Point d'entrée de la bibliothèque partagée de bureau (libfirmament.so) utilisée par Python. */
#include "firmament.h"

/* Force l'inclusion de tous les symboles du cœur dans la bibliothèque partagée. */
void *fm__keep[] = {
    (void *)fm_create, (void *)fm_destroy, (void *)fm_load_stars, (void *)fm_load_constellations,
    (void *)fm_load_names, (void *)fm_star_count, (void *)fm_constellation_count,
    (void *)fm_set_location, (void *)fm_set_declination, (void *)fm_set_azimuth_offset,
    (void *)fm_get_azimuth_offset, (void *)fm_update, (void *)fm_orient_rotation_vector,
    (void *)fm_orient_matrix, (void *)fm_orient_aim, (void *)fm_has_orientation, (void *)fm_frame,
    (void *)fm_frame_labels, (void *)fm_frame_flags, (void *)fm_view_azimuth, (void *)fm_view_altitude,
    (void *)fm_set_target, (void *)fm_get_target, (void *)fm_target_visible, (void *)fm_target_off_axis,
    (void *)fm_pick, (void *)fm_search, (void *)fm_name, (void *)fm_describe_short, (void *)fm_altaz,
    (void *)fm_info, (void *)fm_refresh_guide, (void *)fm_guide_text, (void *)fm_status_text,
    (void *)fm_calibrate, (void *)fm_load_facts, (void *)fm_center, (void *)fm_center_text,
    (void *)fm_load_messier, (void *)fm_dso_count, (void *)fm_load_outlines,
};
