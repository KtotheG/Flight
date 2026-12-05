#include "airspace_core.h"
#include <math.h>
#include <string.h>
#define PI 3.14159265358979323846
#define RAD (PI/180.0)
#define R_NM 3440.065
static double clamp(double a,double l,double h){return fmax(l,fmin(h,a));}
static bool valid(Geo g){return isfinite(g.lat)&&isfinite(g.lon)&&fabs(g.lat)<=90&&fabs(g.lon)<=180;}
bool air_bounds(Geo g,double d,Bounds *o){
 if(!o||!valid(g)||!isfinite(d)||d<=0||d>200||fabs(g.lat)>=85)return false;
 double dy=d/2/R_NM/RAD,dx=dy/cos(g.lat*RAD);
 if(g.lat-dy < -85 || g.lat+dy>85 || g.lon-dx < -180 || g.lon+dx>180)return false;
 *o=(Bounds){g.lon-dx,g.lat-dy,g.lon+dx,g.lat+dy};return true;
}
Geo air_pixel_geo(Bounds b,double x,double y,unsigned w,unsigned h){
 if(!w||!h||!isfinite(x)||!isfinite(y)||x<0||y<0||x>=w||y>=h||!isfinite(b.north)||!isfinite(b.south)||!isfinite(b.west)||!isfinite(b.east)||b.north<=b.south||b.east<=b.west)return (Geo){NAN,NAN};
 return (Geo){b.north-(y+.5)/h*(b.north-b.south),b.west+(x+.5)/w*(b.east-b.west)};
}
double air_distance_nm(Geo a,Geo b){if(!valid(a)||!valid(b))return NAN;double p=(b.lat-a.lat)*RAD,l=(b.lon-a.lon)*RAD;double h=pow(sin(p/2),2)+cos(a.lat*RAD)*cos(b.lat*RAD)*pow(sin(l/2),2);return 2*R_NM*asin(sqrt(clamp(h,0,1)));}
double air_solar_elevation(Geo g,int64_t t){
 if(!valid(g))return NAN;
 double jd=t/86400.0+2440587.5,T=(jd-2451545.0)/36525.0;
 double L=fmod(280.46646+T*(36000.76983+T*.0003032),360),M=(357.52911+T*(35999.05029-.0001537*T))*RAD;
 double e=.016708634-T*(.000042037+.0000001267*T);
 double c=sin(M)*(1.914602-T*(.004817+.000014*T))+sin(2*M)*(.019993-.000101*T)+sin(3*M)*.000289;
 double omega=(125.04-1934.136*T)*RAD,lambda=(L+c-.00569-.00478*sin(omega))*RAD;
 double eps=(23+(26+(21.448-T*(46.815+T*(.00059-T*.001813)))/60)/60+.00256*cos(omega))*RAD;
 double dec=asin(sin(eps)*sin(lambda)),y=pow(tan(eps/2),2),l=L*RAD;
 double eq=4/RAD*(y*sin(2*l)-2*e*sin(M)+4*e*y*sin(M)*cos(2*l)-.5*y*y*sin(4*l)-1.25*e*e*sin(2*M));
 double mins=fmod(t/60.0,1440.0);if(mins<0)mins+=1440;
 double ha=(fmod(mins+eq+4*g.lon+1440,1440)/4-180)*RAD;
 return asin(clamp(sin(g.lat*RAD)*sin(dec)+cos(g.lat*RAD)*cos(dec)*cos(ha),-1,1))/RAD;
}
static double smooth(double x){x=clamp(x,0,1);return x*x*(3-2*x);}
Lighting air_lighting(double e){if(!isfinite(e))return (Lighting){1,0};return (Lighting){.07+.93*smooth((e+12)/18),smooth((-e+2)/14)};}
uint16_t air_composite565(uint16_t d,uint16_t n,Lighting l){if(!isfinite(l.day)||!isfinite(l.lights))l=(Lighting){1,0};l.day=clamp(l.day,0,1);l.lights=clamp(l.lights,0,1);unsigned dr=(d>>11)&31,dg=(d>>5)&63,db=d&31,nr=(n>>11)&31,ng=(n>>5)&63,nb=n&31;unsigned r=(unsigned)round(clamp(dr*l.day+nr*l.lights,0,31)),g=(unsigned)round(clamp(dg*l.day+ng*l.lights,0,63)),b=(unsigned)round(clamp(db*l.day+nb*l.lights,0,31));return (uint16_t)((r<<11)|(g<<5)|b);}
bool air_icao(const char *s,char out[5]){if(!s||!out||strlen(s)!=4)return false;char b[5];for(int i=0;i<4;i++){char c=s[i];if(c>='a'&&c<='z')c-=32;if(c<'A'||c>'Z')return false;b[i]=c;}b[4]=0;memcpy(out,b,5);return true;}
int air_report_age(int64_t obs,int64_t now){if(obs<=0||now<=0)return 3;if(obs>now)return obs-now>120?3:0;int64_t d=now-obs;return d>7200?2:d>3600?1:0;}
