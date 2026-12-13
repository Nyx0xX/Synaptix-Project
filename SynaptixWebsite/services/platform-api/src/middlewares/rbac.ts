import type { NextFunction, Request, Response } from 'express';
import { hasPermission, type Permission } from '@reforged-faith/shared-contracts';
import { sendError } from './responseEnvelope.js';

export function requirePermission(permission: Permission) {
  return (req: Request, res: Response, next: NextFunction): void => {
    if (!req.auth) {
      sendError(res, 401, 'UNAUTHORIZED', 'Authentication required.');
      return;
    }

    if (!hasPermission(req.auth.staffRole, permission)) {
      sendError(
        res,
        403,
        'FORBIDDEN',
        `Missing required permission '${permission}'.`,
      );
      return;
    }

    next();
  };
}
