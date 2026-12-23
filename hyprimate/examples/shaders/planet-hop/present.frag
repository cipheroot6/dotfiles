layout(location=0) out vec4 color;
uniform highp sampler2D sceneColor;
void main(){
 if(hypr_progress<=0.0){color=vec4(textureLod(st,hypr_uv,0.0).rgb,1.0);return;}
 if(hypr_progress>=1.0){color=vec4(textureLod(dt,hypr_uv,0.0).rgb,1.0);return;}
 color=vec4(textureLod(sceneColor,hypr_uv,0.0).rgb,1.0);
}
