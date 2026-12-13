export type StaffRole =
  | 'administrator'
  | 'developer'
  | 'game_master'
  | 'customer_support'
  | 'content_manager';

export type Permission =
  | 'server:status:read'
  | 'server:maintenance:manage'
  | 'accounts:read'
  | 'accounts:moderate'
  | 'accounts:currency:adjust'
  | 'characters:read'
  | 'characters:items:distribute'
  | 'store:catalog:manage'
  | 'store:orders:read'
  | 'store:coupons:manage'
  | 'tickets:read'
  | 'tickets:respond'
  | 'news:publish'
  | 'audit:read'
  | 'staff:roles:manage';

export const ROLE_PERMISSIONS: Record<StaffRole, readonly Permission[]> = {
  administrator: [
    'server:status:read',
    'server:maintenance:manage',
    'accounts:read',
    'accounts:moderate',
    'accounts:currency:adjust',
    'characters:read',
    'characters:items:distribute',
    'store:catalog:manage',
    'store:orders:read',
    'store:coupons:manage',
    'tickets:read',
    'tickets:respond',
    'news:publish',
    'audit:read',
    'staff:roles:manage',
  ],
  developer: [
    'server:status:read',
    'server:maintenance:manage',
    'accounts:read',
    'characters:read',
    'characters:items:distribute',
    'store:catalog:manage',
    'audit:read',
  ],
  game_master: [
    'server:status:read',
    'accounts:read',
    'accounts:moderate',
    'characters:read',
    'characters:items:distribute',
    'tickets:read',
    'tickets:respond',
    'audit:read',
  ],
  customer_support: [
    'server:status:read',
    'accounts:read',
    'characters:read',
    'store:orders:read',
    'tickets:read',
    'tickets:respond',
  ],
  content_manager: [
    'server:status:read',
    'store:catalog:manage',
    'news:publish',
  ],
};

export const STAFF_ROLE_RANK: Record<StaffRole, number> = {
  administrator: 4,
  developer: 3,
  game_master: 2,
  customer_support: 1,
  content_manager: 1,
};

export function staffRoleRank(role: StaffRole | null | undefined): number {
  return role ? STAFF_ROLE_RANK[role] : 0;
}

export function hasPermission(role: StaffRole | undefined | null, permission: Permission): boolean {
  if (!role) return false;
  return ROLE_PERMISSIONS[role].includes(permission);
}
