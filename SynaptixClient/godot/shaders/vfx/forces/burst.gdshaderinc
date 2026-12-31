// One premultiplied pass per phase. Alpha absorbs light in basalt, smoke and char.
// The rest contributes radiance only. All animation is local to the slot clock.
uniform sampler2D field : filter_linear_mipmap, repeat_enable;
uniform float quality;
uniform bool calm;
uniform bool crowd;
uniform float gain = 1.0;
// Height of the real ground above the plane, in a 9 x 9 grid around the point. x: metres per cell.
uniform float bumps_cast[81];
uniform float bumps_attack[81];
uniform vec2 bump_cell = vec2(.6,1.75); // cast, attack

instance uniform float phase;
instance uniform vec4 clock; // seconds, rank, variation, visibility
instance uniform vec4 plane = vec4(0.,1.,0.,0.);
varying flat int layer;
varying flat vec3 params;
varying float energy;
varying float clearance;
varying float leading;
varying vec3 surface_dir;
varying vec3 stone_local;
const vec3 HOT = FIRE ? vec3(1.,.77,.19) : vec3(.54,.95,1.);
const vec3 EDGE = FIRE ? vec3(1.,.115,.003) : vec3(.025,.32,1.);
const vec3 DEEP = FIRE ? vec3(.42,.009,.001) : vec3(.04,.034,.62);

float sat(float x){return clamp(x,0.,1.);}
float fade(float a,float b,float x){return 1.-smoothstep(a,b,x);}
float hash(float p){
	p=fract(p*.1031);
	p*=p+33.33;
	return fract(p*(p+p));
}
vec3 rand3(float x){return vec3(hash(x+9.),hash(x+35.),hash(x+75.));}
vec3 radial(float a){return vec3(cos(a),0.,sin(a));}
float bump(int i){return phase<.5?bumps_cast[i]:bumps_attack[i];}
float floor_y(vec3 p){
	float flat_y=-dot(plane.xz,p.xz)/max(plane.y,.2);
	if(phase>1.5)return flat_y;
	vec2 g=clamp(p.xz/(phase<.5?bump_cell.x:bump_cell.y)+4.,vec2(0.),vec2(7.999));
	ivec2 c=ivec2(g);
	vec2 f=g-vec2(c);
	int i=c.y*9+c.x;
	return flat_y+mix(mix(bump(i),bump(i+1),f.x),mix(bump(i+9),bump(i+10),f.x),f.y);
}
vec3 rough(float t,float key){
	float x=t*7.;
	float y=t*31.;
	return (mix(rand3(floor(x)+key),rand3(floor(x)+key+1.),fract(x))-.5)*1.32+
		(mix(rand3(floor(y)+key+18.),rand3(floor(y)+key+19.),fract(y))-.5)*.66;
}
vec3 trunk(float v,float key,float height){
	vec3 n=rough(v,key)+.17*rough(v*2.47,key+1.);
	return vec3(n.x*1.18,v*height,n.z*.93)*vec3(smoothstep(0.,.13,v),1.,smoothstep(0.,.1,v));
}
// x, z, contact time, relative radius. The first fireball hits the centre.
vec4 shower(int i,float rank){
	if(rank<1.5){
		if(i==0)return vec4(0.,.2,.2,.77+.2*rank);
		if(i==1)return vec4(-1.15,.12,.3,.53);
		if(i==2)return vec4(1.35,-.65,.34,.58);
		if(i==3)return vec4(-.15,-1.65,.39,.44);
		return vec4(0.);
	}
	if(i==0)return vec4(0.,.5,.4,1.26);
	if(i==1)return vec4(4.,.5,.6,.76);
	if(i==2)return vec4(-4.,.5,.7,1.04);
	if(i==3)return vec4(0.,-3.,.78,.71);
	if(i==4)return vec4(0.,3.,.86,.64);
	if(i==5)return vec4(3.,2.,.92,.79);
	if(i==6)return vec4(-2.,1.,1.,.51);
	return vec4(3.,-1.5,1.08,.69);
}

void vertex(){
	int kind=int(UV2.x+.5);
	surface_dir=vec3(0.,0.,1.);
	leading=0.;
	stone_local=VERTEX;
	layer=kind;
	float id=UV2.y;
	float t=clock.x;
	float rank=clock.y;
	float seed=clock.z*67.+INSTANCE_CUSTOM.w*2.2;
	float key=id*5.31+seed+float(kind)*13.;
	vec3 s=rand3(key);
	float u=UV.x*2.-1.;
	float v=UV.y;
	float hit=FIRE && rank>1.5?.4:.2;
	float age=t-hit;
	bool cast=phase<.5;
	bool victim=phase>1.5;
	bool attack=!cast&&!victim;
	float r=FIRE?(rank>1.5?5.7:2.8+rank*.68):3.55+rank*.64;
	float h=rank>1.5?9.7:6.5+rank;
	float time=cast?t/.92:(victim?t/.86:age);
	vec3 right=INV_VIEW_MATRIX[0].xyz;
	vec3 up=INV_VIEW_MATRIX[1].xyz;
	vec3 eye=INV_VIEW_MATRIX[2].xyz;
	vec3 origin=MODEL_MATRIX[3].xyz;
	float px=max(.001,distance(CAMERA_POSITION_WORLD,origin)*2./(abs(PROJECTION_MATRIX[1][1])*VIEWPORT_SIZE.y));
	vec3 p=vec3(0.);
	vec2 q=vec2(u,v*2.-1.);
	float a=1.;
	float turn=s.x*TAU+seed;
	float charge=smoothstep(0.,.68,time)*fade(.78,1.,time);
	float linger=rank>1.5?1.:.64;
	float extra=max(quality-2.,0.);
	float tail=rank>1.5?extra*.24:0.;
	float jump=0.;
	float pulse=1.;
	// Keep the strike footprint fixed. Re-ionise the channel after each short lull.
	if(!FIRE && attack && !calm && !crowd){
		jump=step(.321,t)+step(.456,t)+step(.582,t);
		float dip=min(abs(t-.319),min(abs(t-.454),abs(t-.580)));
		pulse=.42+.58*smoothstep(.002,.033,dip);
	}
	float jitter=seed+jump*11.6;
	params=vec3(s.x,age,rank);
	if(kind==0){
		float radius=cast?1.72+rank*.22:r*1.19;
		p=vec3(q.x,0.,q.y)*radius;
		p.y=floor_y(p)+.07;
		a=(cast?charge:fade(.38*linger,(FIRE?1.72:1.22)*linger+tail,age))*(1.-plane.w);
		if(crowd)a*=.7;
	}else if(kind==1){
		float life=cast?charge:(victim?fade(.0,.38,t):step(0.,age)*fade(0.,.27,age));
		float radius=cast?1.03:(victim?.96:(1.9+.65*rank));
		p.y=cast?1.05+1.5*time:(victim?1.12:.53);
		p+=right*q.x*radius*1.5+up*q.y*radius;
		if(attack && !FIRE && rank>1.5){
			// Three coincident fronts resolve sub-frame damage markers as a widening pulse.
			life+=step(.01,age)*fade(.01,.15,age)*.26+step(.02,age)*fade(.02,.17,age)*.21;
		}
		a=life*(crowd?.6:1.);
	}else if(kind==2 || kind==13 || kind==11){
		bool jet=kind==11;
		bool debris=kind==13;
		float dt=cast?time:(victim?t:age);
		if(FIRE&&attack&&rank>1.5&&!jet){
			// Redistribute the same spark budget across the first and last impacts.
			dt-=s.y<.54?floor(s.y*5.)*.15:.607+.146*s.z;
		}
		float progress=sat(dt/(jet?.19+s.y*.22:.52+s.y*.54));
		a=step(0.,dt)*fade(.45,1.,progress);
		float d=progress*(1.8-.8*progress);
		vec3 dir=radial(turn+id*1.61);
		vec3 vel=dir*(.65+s.z)+vec3(0.,.2+s.y*1.26,0.);
		float size=.016+s.z*.034;
		if(cast){
			p=radial(turn+t*3.)*(1.7-time*1.35);
			p.y=time*(1.+2.1*s.y);
			a=charge;
			vel=vec3(0.,1.,0.);
		}else{
			p=dir*(d*r*(.35+s.x*.87));
			p.y=.15+(s.y+.14)*(jet?2.4:3.8)*4.*progress*(1.-progress);
			if(victim){p=p*.31+vec3(0.,.96,0.);a*=.8;}
			if(debris)p.y+=.34*progress;
			if(attack)p.y+=floor_y(p);
			vel.y-=(jet?1.:2.)*progress;
		}
		if(debris){size*=2.5;p.y+=.4;}
		vec3 side=normalize(cross(eye,vel)+vec3(.0001));
		p+=side*u*max(size,px*1.5)+normalize(vel)*q.y*size*(jet?18.:(debris?1.15:3.5));
	}else if(kind==3){
		float angle=id*2.4+v*4.6+t*(FIRE?4.7:-5.2)+seed;
		
		float radius=cast?(1.45-.97*time+.15*rank)*(1.2-.75*v):.64;
		float y=.13+v*(1.75+.85*time);
		float width=.11;
		a=cast?charge:fade(.09,.68,t);
		if(!attack && id>1.+rank+quality*.4)a=0.;
		if(attack){
			radius=r*(.28+.76*v)*smoothstep(-.12,.16,age);
			y=.14+.28*sin(v*PI)+s.y*.45;
			width=.12;
			a=step(-.1,age)*fade(.09,.62*linger,age);
		}
		p=radial(angle)*radius+vec3(0.,y,0.);
		if(!FIRE)p+=rough(v,seed+id)*.23;
		if(attack||cast)p.y+=floor_y(p);
		p+=up*u*width*(cast?1.65:1.);
		if(cast && FIRE) p.y+=.13*sin(angle*3.);
		a*=sin(PI*v);
	}else if(kind==4 || kind==5){
		bool branch=kind==5;
		float axis=branch?0.:id;
		float start=.29+.57*s.y;
		float move=calm?0.:.09*sin(t*23.);
		float f=branch?start:v;
		vec3 base=trunk(f,jitter+axis*5.,h)+move*rough(f,jitter+42.)*smoothstep(.0,.11,f);
		vec3 side=right;
		float width=.48;
		a=fade(.18*linger,.68*linger,age)*pulse;
		if(branch){
			// Advance strictly along the ray. Only the transverse, interior part can wander.
			vec3 path=radial(id*2.4+seed+jump*.54)*(1.4+1.85*s.x)-vec3(0.,min(start*h*.83,1.35+2.8*s.z),0.);
			side=normalize(cross(eye,path)+vec3(.0001));
			float segment=sin(PI*v);
			vec3 offset=rough(v,key+jump*17.)*.35+rough(2.83*v,key+91.)*.087;
			offset-=path*dot(offset,path)/dot(path,path);
			base+=path*v+offset*segment;
			width=.145;
			a*=1.08*(1.-v*.55);
			if(rank<.5 && id>=4.)a=0.;
		}else if(axis>0.){
			// Level 4 forks the descent. Level 7 adds the 0.21, 0.22 and 0.30 s strokes.
			float delay=rank<1.5?.0:(id<1.5?.01:(id<2.5?.02:.10));
			vec3 offset=radial((id-1.)*2.0944+seed+.13)*(rank<1.5?1.23:2.02);
			base+=offset*(.79+.18*f)+radial(f*3.6+axis*2.4)*f*.53;
			base.y+=floor_y(offset*.79)*(1.-f);
			width=rank<1.5?.27:.31;
			float front=smoothstep(delay-.051,delay,age+.046*f);
			a*=front*(.73+.32*fade(.0,.125,age-delay));
			if(rank<.5 || (rank<1.5 && id>1.5))a=0.;
			if(id>3.5){
				base.xz*=1.57;
				width=.17;
				a*=.69;
			}
		}
		float taper=branch?pow(max(1.-v,0.),.72):smoothstep(.0,.063,v)*fade(.90,1.,v);
		p=base+side*u*max(width,px*2.1)*taper;
		a*=smoothstep(.07,.21,t+f*.18)*fade(.92,1.,v);
		if(crowd)a*=.66;
	}else if(kind==6){
		float angle=id*PI/3.+seed+floor(id/6.)*.38;
		vec3 ray=radial(angle);
		float d=r*(.77+.22*s.z)*v;
		float lift=(.5+s.y*1.38)*(.76+.22*rank);
		float arch=sin(PI*v);
		p=ray*d;
		p.y=.085+arch*lift+floor_y(p);
		vec3 bend=ray*r+vec3(0.,PI*cos(PI*v)*lift+floor_y(ray*r),0.);
		vec3 side=normalize(cross(eye,bend)+vec3(.0001));
		vec3 fray=rough(v,key+jitter)*.48+rough(v*2.8,key+31.+jump)*.09;
		p+=(fray-ray*dot(ray,fray))*arch+side*u*.157*pow(max(0.,1.-v),.62);
		float delay=rank>1.5?mod(id,3.)*.01:0.;
		a=smoothstep(-.11,.0,age-delay-v*.035)*fade(.23*linger,.81*linger,age)*(id<6.?1.:.56);
		a*=fade(.91,1.,v)*(.6+.4*pulse);
		if(rank<.5 && id>=6.)a=0.;
	}else if(kind==23){
		// Upper-tier sheet lightning travels out through the storm cap.
		vec3 dir=radial(id*2.4+seed);
		p=dir*v*(3.3+.66*extra+1.16*s.z);
		p.y=h-1.64-1.92*v*v*s.y;
		p+=rough(v,key+jitter)*sin(PI*v)*.58+up*u*.162*(1.-v);
		a=rank>1.5?fade(.19,.72+tail,age)*(.39+.5*pulse)*fade(.84,1.,v):0.;
	}else if(kind==24){
		p=radial(id*2.4+seed+t*.28)*(2.7+s.z*(1.+extra*.66));
		p.y=h-1.78+s.y*1.06;
		p+=right*q.x*2.56+up*q.y*1.39;
		a=rank>1.5?fade(.19,.96+tail,age):0.;
	}else if(kind==7){
		float angle=v*TAU+t*(1.+s.x)+seed;
		p=radial(angle)*(1.1+id*.68+u*.67+.26*sin(angle*5.));
		p.y=h-1.42+sin(angle*3.+id)*.32+u*.34;
		a=rank>1.5?fade(.06,.69,age):0.;
		
	}else if(kind==16){
		float angle=t*4.+id*2.4+seed;
		float size=(.16+.19*s.z)*charge;
		p=radial(angle)*(.97+.62*s.y)*(1.-.64*time);
		p.y=.24+time*(1.6+1.52*s.x);
		p+=right*q.x*size+up*q.y*size*(FIRE?1.8:1.);
		a=id<2.+rank+quality*.4?charge:0.;
	}else if(kind==17){
		// Delayed brown-grey fallout, pulled down over the last contacts.
		float k=sat((age-.28-s.x*.3)/(1.05+tail));
		p=radial(turn)*r*(.35+s.y*.43+.26*k);
		p.y=.4+2.9*(1.-k*k)*(.36+s.z)+floor_y(p);
		p+=(right*q.x+up*q.y)*(.45+.81*k);
		a=smoothstep(.0,.23,k)*fade(.56,1.,k)*(rank>1.5?.8:.25);
		if(rank>1.5)a*=fade(.92,1.12,t);
	}else if(kind==15){
		// Turbulent canopy at the head of the discharge.
		p=radial(id*2.4+seed+t*.46)*(1.+s.z*1.68);
		p.y=h-1.53+s.y*.92;
		p+=right*q.x*2.79+up*q.y*1.42;
		a=rank>1.5?fade(.09,.78,age):0.;
	}else if(kind==12){
		vec3 path=INSTANCE_CUSTOM.xyz;
		p=path*v+vec3(0.,1.+sin(v*PI)*.52,0.)+(rough(v,jitter)*.46+rough(v*2.59,key)*.096)*sin(v*PI);
		p+=normalize(cross(eye,path)+vec3(.0001))*u*.14*smoothstep(.0,.045,v)*fade(.94,1.,v);
		a=step(.18,length(path))*fade(.08,.46,t);
	}else if(kind==8||kind==9||kind==14||kind==18){
		vec4 stone=shower(int(id),rank);
		float dt=t-stone.z;
		float flight=rank>1.5?.4:.2;
		float size=stone.w;
		if(rank<.5&&id>=2.)size=0.;
		if(rank>.5 && rank<1.5){
			size*=1.19;
			stone.xy*=1.28;
		}
		
		p=vec3(stone.x,0.,stone.y);
		p.y=floor_y(p)+.28*size;
		vec3 track=vec3(6.6,10.,-4.);
		
		if(kind==14){
			float bloom=rank>1.5?1.+.056*id:(rank>.5?1.23:.95);
			p+=right*q.x*size*1.95*bloom+up*q.y*size*1.76*bloom;
			p.y+=size*(.64+sat(dt)*2.15);
			a=step(0.,dt)*fade(.01,.59,dt);
			if(rank>1.5)a*=fade(.95,1.085,t);
		}else{
			p+=track*(-dt/flight);
			a=step(-flight,dt)*fade(-.01,.066,dt);
			if(kind==18){
				p+=(right*q.x+up*q.y)*size*1.85;
			}else if(kind==8){
				vec3 side=normalize(cross(track,eye)+vec3(.0001));
				p+=side*q.x*size*1.5+normalize(track)*size*(v*6.3-.38);
			}else{
				if(quality<.5){
					p+=(right*q.x+up*q.y)*size*1.21;
				}else{
					float angle=seed+id*1.763+t*(3.2+s.z*3.);
					vec3 rock=VERTEX;
					rock.yz=mat2(vec2(cos(angle),sin(angle)),vec2(-sin(angle),cos(angle)))*rock.yz;
					rock.xy=mat2(vec2(.8,.6),vec2(-.6,.8))*rock.xy;
					leading=dot(normalize(rock),normalize(-track));
					p+=size*rock;
					surface_dir=mat3(VIEW_MATRIX)*rock;
				}
			}
		}
		params.y=dt;
		if(size==0.)a=0.;
	}else if(kind==25){
		// Ablated splinters roll off the windward face and trail each larger stone.
		float parent=mod(id,4.);
		vec4 stone=shower(int(parent),rank);
		float dt=t-stone.z;
		vec3 track=vec3(6.6,10.,-4.);
		float k=fract(2.7*t+s.y);
		vec3 path=normalize(track);
		vec3 wing=normalize(cross(path,eye)+vec3(.0001));
		float sign_x=mod(floor(id/4.),2.)<.5?-1.:1.;
		float size=(.054+.093*s.x)*stone.w;
		p=vec3(stone.x,0.,stone.y);
		p.y=floor_y(p)+.28*stone.w;
		p+=track*(-dt/.4)+path*k*stone.w*4.1;
		p+=wing*sign_x*(.57+k*(1.1+extra*.42))*stone.w+radial(turn)*(.34+k*.51);
		p+=(wing*u+path*q.y*(1.44+k*2.38))*size;
		a=rank>1.5?step(-.4,dt)*fade(.0,.036,dt)*smoothstep(.0,.11,k)*fade(.63,1.,k):0.;
	}else if(kind==19){
		// At 0.78 s individual contacts begin feeding a common rolling fireball.
		// The largest lobes meet at 1.08 s, then open away from the target.
		float dt=t-1.08;
		float growth=.36*smoothstep(-.32,-.08,dt)+.64*smoothstep(-.124,.0,dt);
		float after=sat(dt/.48);
		float angle=seed+id*2.39996;
		float reach=(.38+.52*s.x)+growth*(1.49+.75*s.z)+after*2.4;
		float size=(.36+1.95*growth+.24*after)*(.78+.33*s.y);
		p=radial(angle)*reach;
		p.y=floor_y(p)+size*(.49+.65*s.y)+after*2.8;
		if(id<.5){
			p=vec3(0.,1.07+growth*1.18+after*4.,0.);
			size=(1.1+growth*2.38)*(1.-.68*after);
		}
		if(id>=9.){
			reach+=.56*extra;
			p=radial(angle)*reach;
			// Lobes further out sit lower, so the fireball keeps one round outline.
			float spread=reach-after*2.4;
			p.y=floor_y(p)+.88+growth*sqrt(max(0.,11.-spread*spread))*(.55+.35*s.z)+after*3.2;
			size*=.88;
		}
		p+=size*(right*q.x+up*q.y*(1.06+.31*s.z));
		a=rank>1.5?smoothstep(-.32,-.035,dt)*fade(.045,.31+.047*s.x,dt):0.;
		if(id<.5)a*=fade(.0,.195,dt);
		if(id>11.5)a*=fade(.0,.315,dt);
		params.y=dt;
	}else if(kind==20){
		float dt=t-1.08;
		float k=sat((dt+.19)/(1.19+tail));
		float angle=id*2.4+seed+dt*.23;
		float size=(1.07+1.21*s.z)*(.54+k*.87);
		p=radial(angle)*(1.77+s.x*1.64+k*1.6);
		p.y=floor_y(p)+.56+(.7+5.1*k)*(.7+s.y*.82);
		if(id>=5.)p.y+=1.21+s.z*1.88;
		p.x+=k*.78;
		p+=size*(right*q.x+up*q.y*1.27);
		a=rank>1.5?smoothstep(.015,.16,dt)*fade(.26,1.,k):0.;
		params.y=k;
	}else if(kind==21){
		// Ballistic fragments have different drag, mass and spin at the final contact.
		float dt=t-1.08+.036+.114*s.y;
		float k=sat(dt/(.63+.4*s.z));
		float angle=id*2.39996+seed;
		vec3 dir=radial(angle);
		float size=.056+.145*s.x*s.x;
		if(id>18.)size*=.79;
		p=dir*(.36+(1.-(1.-k)*(1.-k))*(2.2+4.96*s.z));
		p.y=floor_y(p)+.38+4.*k*(1.-k)*(1.1+4.24*s.y);
		float theta=turn+dt*(5.+s.z*13.);
		vec2 spin=mat2(vec2(cos(theta),sin(theta)),vec2(-sin(theta),cos(theta)))*q;
		p+=(right*spin.x+up*spin.y*1.6)*size;
		a=rank>1.5?step(0.,dt)*fade(.69,1.,k):0.;
		params.y=k;
	}else if(kind==22){
		float dt=t-1.08-id*.071;
		float k=sat((dt+.048)/.5);
		float angle=TAU*v;
		float size=1.08+(1.-pow(1.-k,3.))*(5.53-.47*id);
		p=radial(angle)*(size+u*(.44+.46*k));
		p.y=floor_y(p)+.085+.21*(1.-u)+.19*id;
		a=rank>1.5?smoothstep(-.048,0.,dt)*fade(.042,.41,dt)*(1.-plane.w):0.;
		params.y=k;
	}else if(kind==10){
		float dt=victim?t:age;
		if(victim&&rank>1.5)dt-=mod(id-20.,3.)*.2;
		float k=sat(dt/(victim?.54:1.21));
		float radius=(.35+s.z*.51)*(1.+k*1.64)*(victim?1.:(.78+.22*rank));
		p=radial(turn)*(victim?.32:(.46+r*1.05*k)*(.52+s.x));
		p.y=victim?.92+dt*1.2:.44+k*(.52+s.y*3.1)+floor_y(p);
		p+=(right*q.x+up*q.y*(victim?1.62:1.))*radius*(victim?.63:1.);
		if(victim)p.y+=.16;
		a=step(0.,dt)*fade(.3,1.,k);
		if(!victim && rank>1.5)a*=fade(.83,1.015,t);
		params.y=k;
	}
	// Only collapse an entire card. A single collapsed strip vertex creates a long wedge.
	if(a<=.0001 && kind!=3 && kind!=4 && kind!=5 && kind!=6 && kind!=12 && kind!=23)p=vec3(0.);
	clearance=plane.w>.5?8.:dot(p,plane.xyz);
	energy=max(0.,a)*clock.w*gain*(calm?.52:1.)*smoothstep(.55,2.6,distance(CAMERA_POSITION_WORLD,origin));
	VERTEX=(VIEW_MATRIX*vec4(origin+p,1.)).xyz;
}

vec3 flame(float c){
	return DEEP*sat(c*3.)+EDGE*(c*1.4)+HOT*max(0.,c-.58)*2.4+vec3(1.,.94,.75)*max(c-1.26,0.)*3.;
}
void fragment(){
	vec2 q=UV*2.-1.;
	float r=length(q);
	float x=abs(q.x);
	float t=clock.x;
	float age=params.y;
	float seed=params.x;
	float rank=params.z;
	vec3 rgb=vec3(0.);
	float absorb=0.;
	if(layer==0){
		float d=age;
		float theta=atan(q.y,q.x+.00001);
		float px=min(.045,fwidth(r));
		float wave=.17+.71*(1.-exp(-max(0.,d)*6.));
		float edge=abs(r-wave);
		float line=fade(.004,.012+px,edge);
		float rim=fade(.002,.006+px,abs(r-.809));
		float pulse=step(0.,d)*fade(.12,.68,d);
		float heat=exp(-r*r*6.);
		if(crowd){
			rgb=EDGE*(rim+heat*.51+line*pulse);
		}else{
			vec4 n=texture(field,q*.74+clock.z);
			float ray=abs(fract(theta*1.909859+t*.12)-.5);
			float forks=smoothstep(.53,.91,n.g)*fade(.32,.84,r);
			float tick=fade(.011,.024,ray)*fade(.02,.066,abs(r-.79));
			float braid=fade(.002,.007+px,abs(r-.735+.047*cos(6.*theta+t*3.)));
			if(phase<.5){
				rgb=EDGE*(heat*.68+rim+braid*.81+4.*tick)+HOT*(.7*rim+.64*braid);
			}else{
				float trace=fade(.006,.024+px,abs(r-wave+.1*(n.r-.5)));
				if(FIRE){
					// An irregular caldera and an inner bank of coals surround a cracked basin.
					float margin=r-.807+.033*(n.r-.5)+.008*sin(theta*11.);
					float lip=fade(.004,.016+px,abs(margin));
					float bank=fade(.0,.114,abs(margin+.036))*smoothstep(.23,.76,n.r);
					float dust=fade(.03,.19,abs(r-wave+.32*(n.r-.5)));
					float pressure=rank>1.5?smoothstep(.2,.68,d)*fade(.69,1.12,d):0.;
					forks*=smoothstep(.19,.64,n.r);
					float fireline=lip*(.37+n.b)+bank*(.8+pressure);
					float ground=heat*(.34+1.45*pulse)+pulse*(trace+.57*exp(-edge*16.)+dust*(n.r+.4*n.b));
					rgb=EDGE*(ground+fireline+forks*step(.0,d)*(2.55+pressure*1.5));
					rgb+=HOT*(line*pulse*.44+lip*n.b*.47+forks*(pulse+pressure*.69));
					absorb=.8*step(0.,d)*smoothstep(.08,.7,d)*fade(.24,.62,r+.36*(n.r-.5));
				}else{
					// Six wind channels, one for each ground arc. They curve into a broken rim.
					float curl=fract(theta*.95493-r*.58+t*.46);
					float gust=fade(.002,.021+px,abs(curl-.51))*fade(.6,.835,r)*smoothstep(.18,.56,r);
					float vane=fade(.006,.017+px,abs(r-.814+.118*curl*curl))*smoothstep(.0,.1,curl)*fade(.72,1.,curl);
					float arc=rim*(.53+.47*fade(.0,.43,curl));
					rgb=EDGE*(arc+.86*vane+heat*(.29+1.14*pulse)+pulse*(trace+.69*exp(-edge*16.)));
					rgb+=HOT*(line*pulse*.48+.44*vane+.51*gust)+EDGE*gust*1.38;
				}
			}
		}
		// Ends before the edge of the ground sheet.
		float inside=fade(.86,.995,r);
		rgb*=inside;
		absorb*=inside;
	}else if(layer==1){
		float star=exp(-abs(q.y)*97.)*fade(.0,.94,x);
		float shine=exp(-r*r*12.);
		rgb=EDGE*shine*.97+HOT*(3.3*exp(-r*r*92.)+star*1.9);
	}else if(layer==2||layer==11){
		float e=fade(.0,1.,abs(q.y));
		rgb=(HOT*fade(.0,.48,x)*3.5+EDGE*fade(.0,1.,x))*e*e;
	}else if(layer==3||layer==4||layer==5||layer==6||layer==12||layer==23){
		float width=layer==4?.077:.086;
		float channel=1.;
		if(layer!=3 && !crowd){
			// A fixed texture coordinate in calm mode keeps the fine core stable too.
			float drift=calm?0.:t*.18;
			vec4 n=texture(field,vec2(UV.y*(layer==4?7.7:4.28),seed+drift));
			float tip=sin(PI*UV.y);
			float micro=(n.r-.5)*.49+(n.b-.5)*.16;
			// Perturb the fine core more than the outer corona.
			if(layer==5||layer==6)micro*=1.26;
			x=abs(q.x+micro*tip*fade(.14,.86,x));
			channel=.46+.64*n.a+.51*n.r;
			if(layer!=4)channel*=.67+.49*n.b;
		}
		float px=min(.59,fwidth(q.x)*.5);
		float core=fade(width,width+px+.04,x);
		float aura=exp(-abs(q.x)*4.35)*fade(.64,1.,abs(q.x));
		rgb=EDGE*2.3*aura+HOT*core*3.15+DEEP*fade(0.,1.,x)*.48;
		if(layer==3)rgb*=.61;
		if(layer==4)rgb+=EDGE*exp(-x*3.7)*.75;
		rgb*=channel;
	}else if(layer==24){
		vec4 gas=texture(field,q*.4+vec2(seed,t*.085));
		float mask=fade(.34,.93,r+.44*(gas.r-.5))*fade(.74,.98,r);
		absorb=mask*.73;
		rgb=mask*(DEEP*(.22+gas.r)+EDGE*gas.b*.54+HOT*gas.g*.29);
	}else if(layer==7){
		vec4 n=texture(field,vec2(UV.y*3.+t*.36,q.x*.16+t*.11));
		float m=fade(.0,1.,x)*smoothstep(.15,.84,n.r);
		rgb=EDGE*m*.52+HOT*m*m*.4+DEEP*m*.33;
	}else if(layer==16){
		if(FIRE){
			vec4 n=texture(field,q*.26+vec2(seed,-t*.74));
			float tongue=fade(.1,.89,r+.32*q.y+.52*(n.r-.5))*fade(.81,1.,r);
			rgb=flame(tongue*(.8+n.r));
		}else{
			rgb=EDGE*fade(.0,1.,r)+HOT*3.*fade(.0,.28,abs(q.x)+abs(q.y)*.64);
		}
	}else if(layer==17){
		vec4 n=texture(field,q*.44+seed+vec2(.01,t*.06));
		float fog=fade(.14,.87,r+.54*(n.r-.5))*fade(.7,.88,r);
		absorb=fog*.75;
		rgb=vec3(.115,.073,.055)*absorb*(.3+n.a);
	}else if(layer==15){
		vec4 n=texture(field,q*.38+vec2(seed,t*.12));
		float cloud=fade(.29,.97,r+.31*(n.r-.5))*fade(.71,.98,r);
		rgb=cloud*(DEEP*(.2+n.r)+EDGE*n.r*n.r*.83+HOT*n.g*n.b*.51);
		absorb=.42*cloud;
	}else if(layer==8){
		float v=UV.y;
		vec4 n=texture(field,vec2(q.x*.26,v*.65-t*1.6)+seed);
		float detail=quality>.5?texture(field,vec2(q.x*.91,v*1.66-t*2.56)+n.rb*.11).b:0.;
		float w=(x+.67*(n.r-.5)+.17*(n.b-.5)+detail*.23)*(1.+v*.79);
		float fringe=fade(.37,.97,x)*fade(.35,1.,v)*smoothstep(.37,.86,n.r);
		float fire=fade(.04,1.,w)*fade(.1,1.,v)*smoothstep(.0,.16,v)*(1.16+n.b);
		float billow=fade(.48,1.,x)*fade(.51,1.,v)*smoothstep(.15,.56,n.r)*smoothstep(.06,.45,v);
		absorb=billow*.62;
		rgb=flame(fire)*fade(.78,1.,x)+EDGE*fringe*.75+vec3(.14,.07,.05)*billow;
	}else if(layer==18){
		vec4 gas=texture(field,q*.47+vec2(seed,-t*.83));
		float outflow=fade(.33,.97,r+.36*(gas.r-.5))*fade(.77,.94,r);
		float flare=exp(-abs(r-.42)*11.)*(.36+gas.b)*fade(.8,.94,r);
		rgb=EDGE*outflow*(.51+flare*1.67)+HOT*flare*gas.r;
	}else if(layer==9 && quality>.5){
		vec3 norm=normalize(surface_dir);
		if(norm.z<0.)discard;
		// Locked to the tumbling shell. No UV pinch at the poles.
		vec3 p=stone_local*.43+vec3(seed,seed*.46,0.);
		vec3 w=stone_local*stone_local;
		w*=w; w*=w;
		w/=max(dot(w,vec3(1.)),.000001);
		vec2 st=vec2(p.x+.51*p.y,p.z-.64*p.y);
		vec4 flow=texture(field,st*1.91);
		vec2 warp=.032*flow.rb;
		vec4 n=texture(field,p.zy+warp)*w.x+texture(field,p.xz+warp)*w.y+texture(field,p.xy+warp)*w.z;
		vec4 grit=texture(field,st*6.2);
		float pits=smoothstep(.24,.8,grit.r)*(.45+.55*flow.b);
		float cracks=smoothstep(.17,.82,n.g+.13*grit.b);
		float chips=smoothstep(.46,.94,flow.g)*smoothstep(.23,.66,n.r);
		float vein=cracks*(.46+.86*flow.a)+chips*.48;
		float rim=1.-sat(norm.z);
		float sun=sat(dot(norm,normalize(vec3(-.34,.62,.41))));
		float heat=smoothstep(.41,.89,n.r+.13*grit.r)*(.31+.59*flow.r);
		vec3 crust=mix(vec3(.009,.004,.006),vec3(.21,.089,.051),pits)*(.4+sun);
		float front=smoothstep(-.1,.86,leading);
		float shell=pow(rim,2.25)*(.073+.24*grit.a+front*.96);
		float glaze=front*front*(.17+.65*grit.r);
		rgb=crust*.68+flame(vein*(.84+.43*front)+heat*(.094+front*.38)+shell+glaze)+DEEP*.22*rim;
		absorb=1.;
	}else if(layer==9){
		vec4 n=texture(field,q*.4+seed+vec2(.0,t*.42));
		float d=r+.32*(n.r-.5)+.1*(n.b-.45);
		float body=fade(.63,.69,d);
		float edge=abs(d-.64);
		float fissure=smoothstep(.42,.8,n.g);
		float molten=fissure*(.38+n.a)+smoothstep(.45,.72,n.r)*.34;
		float hot=exp(-edge*18.)*(.96-.65*q.y-.32*q.x)+smoothstep(.48,.66,d)*fade(.67,.86,d)*.23;
		rgb=flame(hot+body*molten)+body*vec3(.081,.016,.011)*n.b;
		absorb=body;
	}else if(layer==10||layer==14){
		vec4 n=texture(field,q*.34+vec2(seed,-t*.42));
		float d=r+(n.r-.5)*.71+(phase>1.5?q.y*.24:.0);
		float mask=fade(.27,.89,d)*fade(.70,.88,r);
		float burn=layer==14?fade(.02,.45,age):fade(.03,.51,age);
		rgb=flame(mask*(.57+n.r+.43*n.b)*burn);
		absorb=mask*(.38+.52*age);
		rgb+=vec3(.094,.054,.037)*absorb*n.a;
	}else if(layer==25){
		float shard=fade(.43,.87,abs(q.x+.28*q.y)+.54*abs(q.y));
		absorb=shard;
		rgb=shard*(vec3(.061,.022,.01)+EDGE*(.57+1.8*smoothstep(.18,.68,x))+HOT*fade(.0,.26,abs(q.y+.41)));
	}else if(layer==19){
		vec2 st=q*.35+vec2(seed*2.,-age*.69);
		vec4 n=texture(field,st);
		vec4 swirl=texture(field,st*1.83+.19*n.rb+vec2(age*.11,-age*.34));
		float rolls=(n.r-.5)*.54+(swirl.r-.5)*.26;
		float dist=r+rolls;
		float mask=fade(.49,.91,dist)*fade(.71,.87,r);
		float edge=fade(.015,.28,abs(dist-.59));
		float fire=fade(.055,.355,age);
		float heat=sat(.23+.78*n.r+.52*swirl.b+.49*edge-.29*q.y)*fire;
		vec3 soot=vec3(.063,.035,.027)*(.48+swirl.r);
		vec3 burn=mix(vec3(.27,.018,.003),vec3(1.42,.255,.009),smoothstep(.2,.82,heat));
		burn+=vec3(.73,.58,.085)*smoothstep(.69,1.,heat)*smoothstep(.22,.83,swirl.r);
		// Local absorption limits additive stacking across the lobes.
		absorb=mask*(.79+.12*n.a);
		rgb=mask*mix(soot,burn,fire)*(.48+.62*swirl.r+.15*fade(.0,.11,abs(age)));
	}else if(layer==20){
		vec4 n=texture(field,q*.37+vec2(seed,-.53*age));
		vec4 turb=texture(field,q*.69+n.rb*.21+vec2(seed,-.67*age));
		float d=r+.52*(n.r-.5)+.22*(turb.b-.5);
		float mask=fade(.33,.91,d)*fade(.69,.845,r);
		absorb=mask*(.51+.27*n.a);
		rgb=absorb*(vec3(.082,.064,.058)*(.58+n.r)+EDGE*fade(.12,.52,age)*(.47-.29*q.y));
	}else if(layer==21){
		float d=max(abs(q.x+.25*q.y),abs(q.y-.16*q.x))+.35*abs(q.y+q.x);
		absorb=fade(.64,.82,d);
		float rim=smoothstep(.33,.76,d)*(.5+.42*q.x);
		rgb=absorb*(vec3(.038,.019,.012)+EDGE*(.12+1.82*rim)*fade(.08,.74,age));
	}else if(layer==22){
		vec4 n=texture(field,vec2(UV.y*6.,age*.21+q.x*.095));
		float band=abs(q.x+.33*(n.r-.5));
		float sheet=fade(.0,.92,band)*(.36+.89*n.b);
		rgb=EDGE*sheet*1.23+HOT*fade(.012,.117,band)*.92;
	}else if(layer==13){
		absorb=fade(.49,.63,abs(q.x+q.y*.26)+abs(q.y)*.67);
		rgb=absorb*(q.x>.21?EDGE*1.6:vec3(.029,.012,.01));
	}
	// Fade both emitted and absorbed light before a billboard intersects the supplied plane.
	if(layer==1 || layer==8 || layer==9 || layer==10 || layer==14 || layer==17 || layer==18 || layer==19 || layer==20 || layer==25){
		float contact=smoothstep(.012,layer==1?.48:(layer==19?.58:.34),clearance);
		rgb*=contact;
		absorb*=contact;
	}
	// With MSAA a varying can pass its range at a triangle edge.
	float power=max(energy,0.);
	ALBEDO=rgb*power;
	ALPHA=sat(absorb*power);
}
