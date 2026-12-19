#pragma once
/* Only originally Chinese display copy is translated. Metric names pass through. */
static unsigned ui_language;
static const char *ui_translate(const char *s)
{
 if(!ui_language)return s;
 static const struct {const char *zh,*en;} words[]={
  {"很低","Very low"},
  {"较低","Low"},
  {"较高","High"},
  {"达到或超过参考值","At/above reference"},
  {"小光源 100 s 参考","Small source 100 s ref."},
  {"自定义筛查分档","Custom scale"},
  {"双击看数据","2x for readings"},
  {"蓝光筛查","Blue screening"},
  {"380-700 nm 估计","380-700 nm EST"},
  {"H 小光源 100 s","H  Small source 100 s"},
  {"照度","Illuminance"},
  {"Ethr 参考","Ethr reference"},
  {"低照度","Low light"},
  {"光谱不足","Limited spectrum"},
  {"超出范围","Out of range"},
  {"低","Low"},
  {"中等","Moderate"},
  {"高","High"},
  {"很高","Very high"},
  {"极高","Extreme"},
  {"已饱和","Saturated"},
  {"无数据","No data"},
  {"紫外线较弱","Low UV"},
  {"可正常户外活动","Outdoor OK"},
  {"敏感肌肤仍需遮阳","Cover skin"},
  {"建议涂抹防晒霜","Sunscreen"},
  {"佩戴太阳镜","Sunglasses"},
  {"遮阳帽，适当防护","Wear a hat"},
  {"减少阳光直晒","Limit sun"},
  {"撑伞并涂防晒霜","Shade + SPF"},
  {"戴帽子及太阳镜","Hat + shades"},
  {"尽快到阴凉处","Seek shade"},
  {"缩短户外停留","Limit outside"},
  {"遮阳并涂防晒霜","Shade + SPF"},
  {"请立即避开直晒","Avoid sun now"},
  {"优先到室内活动","Stay indoors"},
  {"全面遮阳并防晒","Cover + SPF"},
  {"等待有效测量","Wait for data"},
  {"保持传感器无遮挡","Keep clear"},
  {"先做好遮阳防护","Use sun care"},
  {"光线超出量程","Over range"},
  {"等待重新测量","Wait to retry"},
  {"紫外线","UV"},
  {"3秒最大值","3s max"},
  {"防晒建议","Sun care"},
 };
 for(unsigned i=0;i<sizeof(words)/sizeof(*words);i++) {
  unsigned n=0;while(s[n] && s[n]==words[i].zh[n])n++;
  if(!s[n] && !words[i].zh[n])return words[i].en;
 }
 return s;
}
