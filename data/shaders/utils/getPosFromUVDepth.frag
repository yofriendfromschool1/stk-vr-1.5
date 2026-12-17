vec4 getPosFromUVDepth(vec3 uvDepth, mat4 u_inverse_projection_matrix)
{
    vec4 pos = 2.0 * vec4(uvDepth, 1.0) - 1.0;
    // The [3] terms are zero unless the view is off centre, as a headset's
    // eyes are (and in opposite directions).
    pos.xy = pos.xy * vec2(u_inverse_projection_matrix[0][0], u_inverse_projection_matrix[1][1]) +
             vec2(u_inverse_projection_matrix[3][0], u_inverse_projection_matrix[3][1]);
    // So are [3][2] and [3][3], which are only 1 while the near plane is 1 m
    // away. A headset's is a few centimetres, where assuming 1 put every
    // pixel just behind the camera, and the whole view flickered between
    // lit and shadowed with whatever was at that one spot.
    pos.zw = pos.z * u_inverse_projection_matrix[2].zw +
             u_inverse_projection_matrix[3].zw;
    pos /= pos.w;
    return pos;
}
